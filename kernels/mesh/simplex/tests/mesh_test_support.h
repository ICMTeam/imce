// SPDX-License-Identifier: Apache-2.0
// Helpers for the tests of kernels.mesh.simplex, written from the
// definitions and independently of the code under test: determinants,
// the shoelace area, the trilinear map, brute-force incidence and a small
// deterministic generator of test points.
#ifndef IMCE_KERNELS_MESH_SIMPLEX_TESTS_MESH_TEST_SUPPORT_H_
#define IMCE_KERNELS_MESH_SIMPLEX_TESTS_MESH_TEST_SUPPORT_H_

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce::internal_mesh_simplex_test {

inline constexpr double kInf = std::numeric_limits<double>::infinity();
inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Numbers outside the numeric domain (docs/OS.md): not finite, or nonzero
// of magnitude outside [2^-500, 2^500].
inline std::vector<double> OutsideDomain() {
  return {kNaN,
          kInf,
          -kInf,
          0x1p501,
          -0x1p501,
          0x1p-501,
          -0x1p-501,
          std::numeric_limits<double>::denorm_min(),
          std::numeric_limits<double>::max()};
}

// The ends of the numeric domain, which are inside it.
inline std::vector<double> DomainEnds() {
  return {0x1p500, -0x1p500, 0x1p-500, -0x1p-500, 0.0, -0.0};
}

// The bits of a double.
inline std::uint64_t Bits(double x) { return std::bit_cast<std::uint64_t>(x); }

// A point as a fixed array.
template <std::size_t D>
using P = std::array<double, D>;

// det [a b] of two 2D columns.
inline double Det2(const P<2>& a, const P<2>& b) {
  return (a[0] * b[1]) - (a[1] * b[0]);
}

// det [a b c] of three 3D columns, by the rule of Sarrus.
inline double Det3(const P<3>& a, const P<3>& b, const P<3>& c) {
  return (a[0] * b[1] * c[2]) + (b[0] * c[1] * a[2]) + (c[0] * a[1] * b[2]) -
         (c[0] * b[1] * a[2]) - (a[0] * c[1] * b[2]) - (b[0] * a[1] * c[2]);
}

template <std::size_t D>
P<D> Minus(const P<D>& a, const P<D>& b) {
  P<D> r{};
  for (std::size_t k = 0; k < D; ++k) {
    r[k] = a[k] - b[k];
  }
  return r;
}

// The signed area of a simple polygon (shoelace formula).
inline double Shoelace(const std::vector<P<2>>& v) {
  double s = 0.0;
  for (std::size_t i = 0; i < v.size(); ++i) {
    const P<2>& a = v[i];
    const P<2>& b = v[(i + 1) % v.size()];
    s += (a[0] * b[1]) - (b[0] * a[1]);
  }
  return 0.5 * s;
}

// The bilinear (D = 2) or trilinear (D = 3) map of a cell with corners in
// the reference order at reference point xi: the sum over the corners of
// the product of xi_k or 1 - xi_k.
template <std::size_t D>
P<D> Multilinear(const std::vector<P<D>>& corners, const P<D>& xi) {
  // Reference corners in the reference order (VTK and Gmsh).
  const std::array<std::array<int, 3>, 8> ref{{{0, 0, 0},
                                               {1, 0, 0},
                                               {1, 1, 0},
                                               {0, 1, 0},
                                               {0, 0, 1},
                                               {1, 0, 1},
                                               {1, 1, 1},
                                               {0, 1, 1}}};
  P<D> x{};
  for (std::size_t c = 0; c < corners.size(); ++c) {
    double w = 1.0;
    for (std::size_t k = 0; k < D; ++k) {
      w *= ref.at(c).at(k) == 1 ? xi[k] : 1.0 - xi[k];
    }
    for (std::size_t k = 0; k < D; ++k) {
      x[k] += w * corners[c][k];
    }
  }
  return x;
}

// The Jacobian determinant of the multilinear map at xi, by central
// differences of step 2^-20 (exact for a map of degree 1 in each variable,
// up to rounding).
template <std::size_t D>
double MultilinearJacobian(const std::vector<P<D>>& corners, const P<D>& xi) {
  const double h = 0x1p-20;
  std::array<P<D>, D> col{};
  for (std::size_t k = 0; k < D; ++k) {
    P<D> a = xi;
    P<D> b = xi;
    a[k] += h;
    b[k] -= h;
    const P<D> fa = Multilinear(corners, a);
    const P<D> fb = Multilinear(corners, b);
    for (std::size_t r = 0; r < D; ++r) {
      col.at(k)[r] = (fa[r] - fb[r]) / (2.0 * h);
    }
  }
  if constexpr (D == 2) {
    return Det2(col[0], col[1]);
  } else {
    return Det3(col[0], col[1], col[2]);
  }
}

// The coordinates of a vertex of a mesh as a fixed array.
template <std::size_t D>
P<D> At(const UnstructuredMesh<D>& m, index_t v) {
  const GeometryPoint<D> g = m.Vertex(v);
  P<D> p{};
  for (std::size_t k = 0; k < D; ++k) {
    p[k] = g[k];
  }
  return p;
}

// The vertices of cell c in local order.
template <std::size_t D>
std::vector<P<D>> CellCorners(const UnstructuredMesh<D>& m, index_t c) {
  std::vector<P<D>> v;
  v.reserve(static_cast<std::size_t>(CellVertexCount(m.cell_type())));
  for (int j = 0; j < CellVertexCount(m.cell_type()); ++j) {
    v.push_back(At(m, m.CellVertex(c, j)));
  }
  return v;
}

// The signed measure of a simplex (D + 1 vertices) from determinants.
template <std::size_t D>
double SimplexMeasure(const std::vector<P<D>>& v) {
  if constexpr (D == 1) {
    return v[1][0] - v[0][0];
  } else if constexpr (D == 2) {
    return 0.5 * Det2(Minus(v[1], v[0]), Minus(v[2], v[0]));
  } else {
    return Det3(Minus(v[1], v[0]), Minus(v[2], v[0]), Minus(v[3], v[0])) / 6.0;
  }
}

// The sorted vertex list of a cell.
template <std::size_t D>
std::vector<index_t> SortedCell(const UnstructuredMesh<D>& m, index_t c) {
  std::vector<index_t> v;
  v.reserve(static_cast<std::size_t>(CellVertexCount(m.cell_type())));
  for (int j = 0; j < CellVertexCount(m.cell_type()); ++j) {
    v.push_back(m.CellVertex(c, j));
  }
  std::sort(v.begin(), v.end());
  return v;
}

// The cells containing every vertex of `vertices`, by a scan of all cells.
template <std::size_t D>
std::vector<index_t> CellsContaining(const UnstructuredMesh<D>& m,
                                     const std::vector<index_t>& vertices) {
  std::vector<index_t> cells;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    const std::vector<index_t> s = SortedCell(m, c);
    bool all = true;
    for (const index_t v : vertices) {
      all = all && std::binary_search(s.begin(), s.end(), v);
    }
    if (all) {
      cells.push_back(c);
    }
  }
  return cells;
}

// A linear congruential generator (Knuth's MMIX constants) for test
// points; deterministic across platforms.
class Lcg {
 public:
  explicit Lcg(std::uint64_t seed) : state_(seed) {}
  // A double in [0, 1) from the top 53 bits.
  double Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    return static_cast<double>(state_ >> 11) * 0x1p-53;
  }

 private:
  std::uint64_t state_;
};

}  // namespace imce::internal_mesh_simplex_test

#endif  // IMCE_KERNELS_MESH_SIMPLEX_TESTS_MESH_TEST_SUPPORT_H_
