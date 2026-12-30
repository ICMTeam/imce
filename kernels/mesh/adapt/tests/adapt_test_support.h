// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.mesh.adapt tests, written independently of the
// code under test: a pseudo-random generator, exact geometric predicates on
// dyadic coordinates (scaled to integers, 128-bit products), a
// brute-force evaluator of continuous piecewise linear functions, and long
// double measures, fields and non-dyadic meshes from stored coordinates.
#ifndef IMCE_KERNELS_MESH_ADAPT_TESTS_ADAPT_TEST_SUPPORT_H_
#define IMCE_KERNELS_MESH_ADAPT_TESTS_ADAPT_TEST_SUPPORT_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/adapt_transfer.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce::adapt_test {

// A 64-bit linear congruential generator (Knuth's MMIX constants).
class Lcg {
 public:
  explicit Lcg(std::uint64_t seed) : state_(seed) {}
  std::uint64_t Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    return state_ >> 11;
  }
  // Uniform in [0, 1).
  double Uniform() { return static_cast<double>(Next()) * 0x1p-53; }
  // True with probability 1 / n.
  bool OneIn(std::uint64_t n) { return Next() % n == 0; }

 private:
  std::uint64_t state_;
};

// A transfer with every field set, to detect a write by a refused call.
inline AdaptTransfer SentinelTransfer() {
  AdaptTransfer t;
  t.old_vertices = 9;
  t.old_cells = 5;
  t.vertex_offsets = {0, 1};
  t.vertex_sources = {3};
  t.vertex_weights = {0.25};
  t.cell_offsets = {0, 2};
  t.cell_sources = {1, 4};
  t.cell_weights = {0.5, 0.75};
  return t;
}

// Every field of a and b is equal.
inline bool SameTransfer(const AdaptTransfer& a, const AdaptTransfer& b) {
  return a.old_vertices == b.old_vertices && a.old_cells == b.old_cells &&
         a.vertex_offsets == b.vertex_offsets &&
         a.vertex_sources == b.vertex_sources &&
         a.vertex_weights == b.vertex_weights &&
         a.cell_offsets == b.cell_offsets && a.cell_sources == b.cell_sources &&
         a.cell_weights == b.cell_weights;
}

// Marks, each with probability 1 / n.
inline std::vector<std::uint8_t> RandomMarks(Lcg& rng, extent_t count,
                                             std::uint64_t n) {
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(count), 0);
  for (std::uint8_t& m : marks) {
    m = rng.OneIn(n) ? 1 : 0;
  }
  return marks;
}

// 128-bit integers (a GCC and Clang extension) for exact predicates.
__extension__ typedef __int128 Int;  // NOLINT(modernize-use-using)

// The coordinate x times 2^32 as an integer; nullopt when that is not an
// integer below 2^36 in magnitude (the tests use dyadic coordinates of at
// most 32 fraction bits and magnitude below 16), the bound the exact
// predicates below rely on.
inline std::optional<std::int64_t> Scaled(double x) {
  const double s = std::ldexp(x, 32);
  if (!(std::fabs(s) < 0x1p36) || s != std::floor(s)) {
    return std::nullopt;
  }
  return static_cast<std::int64_t>(s);
}

template <std::size_t D>
using IntPoint = std::array<Int, D>;

template <std::size_t D>
std::optional<IntPoint<D>> ScaledPoint(const GeometryPoint<D>& x) {
  IntPoint<D> p{};
  for (std::size_t a = 0; a < D; ++a) {
    const std::optional<std::int64_t> s = Scaled(x[a]);
    if (!s) {
      return std::nullopt;
    }
    p[a] = *s;
  }
  return p;
}

// Whether p lies strictly inside the segment (a, b): collinear and strictly
// between, exactly.
template <std::size_t D>
bool StrictlyInsideSegment(const IntPoint<D>& p, const IntPoint<D>& a,
                           const IntPoint<D>& b) {
  // p = a + t (b - a) with 0 < t < 1: every cross term vanishes and the
  // projection is strictly between.
  for (std::size_t i = 0; i < D; ++i) {
    for (std::size_t j = i + 1; j < D; ++j) {
      if ((p[i] - a[i]) * (b[j] - a[j]) != (p[j] - a[j]) * (b[i] - a[i])) {
        return false;
      }
    }
  }
  Int dot = 0;
  Int len = 0;
  for (std::size_t i = 0; i < D; ++i) {
    dot += (p[i] - a[i]) * (b[i] - a[i]);
    len += (b[i] - a[i]) * (b[i] - a[i]);
  }
  return dot > 0 && dot < len;
}

inline Int Det3(const IntPoint<3>& u, const IntPoint<3>& v,
                const IntPoint<3>& w) {
  return (u[0] * (v[1] * w[2] - v[2] * w[1])) -
         (u[1] * (v[0] * w[2] - v[2] * w[0])) +
         (u[2] * (v[0] * w[1] - v[1] * w[0]));
}

inline IntPoint<3> Minus(const IntPoint<3>& a, const IntPoint<3>& b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

inline IntPoint<3> Cross(const IntPoint<3>& u, const IntPoint<3>& v) {
  return {(u[1] * v[2]) - (u[2] * v[1]), (u[2] * v[0]) - (u[0] * v[2]),
          (u[0] * v[1]) - (u[1] * v[0])};
}

// The 2D orientation of (u, v) on the axes i and j: u_i v_j - u_j v_i.
inline Int Orient(const IntPoint<3>& u, const IntPoint<3>& v, std::size_t i,
                  std::size_t j) {
  return (u[i] * v[j]) - (u[j] * v[i]);
}

inline int Sign(Int x) {
  if (x > 0) {
    return 1;
  }
  return x < 0 ? -1 : 0;
}

inline Int Abs(Int x) { return x < 0 ? -x : x; }

// Whether p lies strictly inside the triangle (a, b, c) in 3D: coplanar
// (a triple product), and, projected onto the two axes other than one on
// which the normal is nonzero, strictly on the inner side of every edge
// (2D orientations with the sign of the triangle's). The scaled
// coordinates are below 2^36 in magnitude, so differences are below 2^37,
// the normal and the orientations below 2^75 and the triple product
// below 2^113: every product fits in 128 bits.
inline bool StrictlyInsideTriangle(const IntPoint<3>& p, const IntPoint<3>& a,
                                   const IntPoint<3>& b, const IntPoint<3>& c) {
  const IntPoint<3> ab = Minus(b, a);
  const IntPoint<3> ac = Minus(c, a);
  if (Det3(ab, ac, Minus(p, a)) != 0) {
    return false;
  }
  const IntPoint<3> n = Cross(ab, ac);
  std::size_t drop = 0;
  for (std::size_t k = 1; k < 3; ++k) {
    if (Abs(n[k]) > Abs(n[drop])) {
      drop = k;
    }
  }
  if (n[drop] == 0) {
    return false;  // a degenerate triangle
  }
  const std::size_t i = (drop + 1) % 3;
  const std::size_t j = (drop + 2) % 3;
  const int s = Sign(Orient(ab, ac, i, j));
  return Sign(Orient(ab, Minus(p, a), i, j)) == s &&
         Sign(Orient(Minus(c, b), Minus(p, b), i, j)) == s &&
         Sign(Orient(Minus(a, c), Minus(p, c), i, j)) == s;
}

// The number of (vertex, cell) pairs in which the vertex lies strictly
// inside an edge of the cell (or, in 3D, strictly inside a face): zero for
// a conforming simplicial mesh. -1 when a coordinate is not dyadic enough.
template <std::size_t D>
extent_t NonConformities(const UnstructuredMesh<D>& m) {
  std::vector<IntPoint<D>> x;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const std::optional<IntPoint<D>> p = ScaledPoint<D>(m.Vertex(v));
    if (!p) {
      return -1;
    }
    x.push_back(*p);
  }
  const int n = CellVertexCount(m.cell_type());
  extent_t bad = 0;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    std::array<index_t, 4> cv{};
    IntPoint<D> lo = x[static_cast<std::size_t>(m.CellVertex(c, 0))];
    IntPoint<D> hi = lo;
    for (int j = 0; j < n; ++j) {
      cv[static_cast<std::size_t>(j)] = m.CellVertex(c, j);
      for (std::size_t a = 0; a < D; ++a) {
        const Int y =
            x[static_cast<std::size_t>(cv[static_cast<std::size_t>(j)])][a];
        lo[a] = y < lo[a] ? y : lo[a];
        hi[a] = y > hi[a] ? y : hi[a];
      }
    }
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      const IntPoint<D>& p = x[static_cast<std::size_t>(v)];
      bool in_box = true;
      for (std::size_t a = 0; a < D; ++a) {
        in_box = in_box && p[a] >= lo[a] && p[a] <= hi[a];
      }
      if (!in_box) {
        continue;
      }
      for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
          if (StrictlyInsideSegment<D>(
                  p,
                  x[static_cast<std::size_t>(cv[static_cast<std::size_t>(i)])],
                  x[static_cast<std::size_t>(
                      cv[static_cast<std::size_t>(j)])])) {
            ++bad;
          }
        }
      }
      if constexpr (D == 3) {
        for (int k = 0; k < 4; ++k) {
          std::array<IntPoint<3>, 3> f{};
          int w = 0;
          for (int j = 0; j < 4; ++j) {
            if (j != k) {
              f[static_cast<std::size_t>(w++)] =
                  x[static_cast<std::size_t>(cv[static_cast<std::size_t>(j)])];
            }
          }
          if (StrictlyInsideTriangle(p, f[0], f[1], f[2])) {
            ++bad;
          }
        }
      }
    }
  }
  return bad;
}

// The barycentric coordinates of x in simplex c of m (solved by Cramer's
// rule in the test).
template <std::size_t D>
std::array<double, D + 1> Barycentric(const UnstructuredMesh<D>& m, index_t c,
                                      const GeometryPoint<D>& x) {
  std::array<GeometryPoint<D>, D + 1> p{};
  for (std::size_t j = 0; j <= D; ++j) {
    p[j] = m.Vertex(m.CellVertex(c, static_cast<int>(j)));
  }
  std::array<double, D + 1> l{};
  if constexpr (D == 1) {
    l[1] = (x[0] - p[0][0]) / (p[1][0] - p[0][0]);
  } else if constexpr (D == 2) {
    const double det = ((p[1][0] - p[0][0]) * (p[2][1] - p[0][1])) -
                       ((p[2][0] - p[0][0]) * (p[1][1] - p[0][1]));
    l[1] = ((x[0] - p[0][0]) * (p[2][1] - p[0][1]) -
            (p[2][0] - p[0][0]) * (x[1] - p[0][1])) /
           det;
    l[2] = ((p[1][0] - p[0][0]) * (x[1] - p[0][1]) -
            (x[0] - p[0][0]) * (p[1][1] - p[0][1])) /
           det;
  } else {
    const auto det3 = [](const GeometryPoint<3>& a, const GeometryPoint<3>& b,
                         const GeometryPoint<3>& c3) {
      return (a[0] * (b[1] * c3[2] - b[2] * c3[1])) -
             (a[1] * (b[0] * c3[2] - b[2] * c3[0])) +
             (a[2] * (b[0] * c3[1] - b[1] * c3[0]));
    };
    const auto sub = [](const GeometryPoint<3>& a, const GeometryPoint<3>& b) {
      return GeometryPoint<3>{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    };
    const GeometryPoint<3> e1 = sub(p[1], p[0]);
    const GeometryPoint<3> e2 = sub(p[2], p[0]);
    const GeometryPoint<3> e3 = sub(p[3], p[0]);
    const GeometryPoint<3> r = sub(x, p[0]);
    const double det = det3(e1, e2, e3);
    l[1] = det3(r, e2, e3) / det;
    l[2] = det3(e1, r, e3) / det;
    l[3] = det3(e1, e2, r) / det;
  }
  double s = 0.0;
  for (std::size_t j = 1; j <= D; ++j) {
    s += l[j];
  }
  l[0] = 1.0 - s;
  return l;
}

// The value at x of the continuous piecewise linear function with nodal
// values u on m: interpolated in the first cell whose barycentric
// coordinates are all at least -1e-12. NaN when no cell holds x.
template <std::size_t D>
double EvaluateP1(const UnstructuredMesh<D>& m, std::span<const double> u,
                  const GeometryPoint<D>& x) {
  for (index_t c = 0; c < m.cell_count(); ++c) {
    const std::array<double, D + 1> l = Barycentric<D>(m, c, x);
    bool inside = true;
    for (const double t : l) {
      inside = inside && t >= -1e-12;
    }
    if (inside) {
      double s = 0.0;
      for (std::size_t j = 0; j <= D; ++j) {
        s += l[j] *
             u[static_cast<std::size_t>(m.CellVertex(c, static_cast<int>(j)))];
      }
      return s;
    }
  }
  return std::nan("");
}

// The index of the first cell of m whose barycentric coordinates at x are
// all at least -1e-12, or -1.
template <std::size_t D>
index_t CellHolding(const UnstructuredMesh<D>& m, const GeometryPoint<D>& x) {
  for (index_t c = 0; c < m.cell_count(); ++c) {
    const std::array<double, D + 1> l = Barycentric<D>(m, c, x);
    bool inside = true;
    for (const double t : l) {
      inside = inside && t >= -1e-12;
    }
    if (inside) {
      return c;
    }
  }
  return -1;
}

// The total measure of the boundary facets of m.
template <std::size_t D>
double BoundaryMeasure(const UnstructuredMesh<D>& m) {
  double s = 0.0;
  for (const index_t f : m.BoundaryFacets()) {
    const GeometryPoint<D> a = m.FacetAreaVector(f);
    double n = 0.0;
    for (const double y : a) {
      n += y * y;
    }
    s += std::sqrt(n);
  }
  return s;
}

// Long double geometry from stored coordinates, written independently of
// the code under test (an 80-bit long double on the x86-64 test host).
using Real = long double;

// The measure |det(x_j - x_0)| / D! of the simplex with corners x.
template <std::size_t D>
Real SimplexMeasureL(const std::array<GeometryPoint<D>, D + 1>& x) {
  std::array<std::array<Real, D>, D> e{};
  for (std::size_t j = 0; j < D; ++j) {
    for (std::size_t k = 0; k < D; ++k) {
      e[j][k] = static_cast<Real>(x[j + 1][k]) - static_cast<Real>(x[0][k]);
    }
  }
  Real det = 0;
  if constexpr (D == 1) {
    det = e[0][0];
  } else if constexpr (D == 2) {
    det = (e[0][0] * e[1][1]) - (e[0][1] * e[1][0]);
  } else {
    // Expansion along the last row.
    det = (e[2][0] * ((e[0][1] * e[1][2]) - (e[0][2] * e[1][1]))) +
          (e[2][1] * ((e[0][2] * e[1][0]) - (e[0][0] * e[1][2]))) +
          (e[2][2] * ((e[0][0] * e[1][1]) - (e[0][1] * e[1][0])));
  }
  const Real factorial = D == 3 ? 6 : static_cast<Real>(D);
  return (det < 0 ? -det : det) / factorial;
}

// The corners of cell c of an UnstructuredMesh.
template <std::size_t D>
std::array<GeometryPoint<D>, D + 1> Corners(const UnstructuredMesh<D>& m,
                                            index_t c) {
  std::array<GeometryPoint<D>, D + 1> x{};
  for (std::size_t j = 0; j <= D; ++j) {
    x[j] = m.Vertex(m.CellVertex(c, static_cast<int>(j)));
  }
  return x;
}

// The largest coordinate magnitude of m.
template <std::size_t D>
double LargestCoordinate(const UnstructuredMesh<D>& m) {
  double big = 0.0;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    for (const double c : m.Vertex(v)) {
      big = std::fmax(big, std::fabs(c));
    }
  }
  return big;
}

// The linear field f(x) = f0 + sum_k a_k x_k of the non-dyadic tests.
struct LinearField {
  double f0 = 0.25;
  std::array<double, 3> a{1.5, -2.0, 0.75};

  template <std::size_t D>
  [[nodiscard]] Real At(const GeometryPoint<D>& x) const {
    Real s = f0;
    for (std::size_t k = 0; k < D; ++k) {
      s += static_cast<Real>(a[k]) * static_cast<Real>(x[k]);
    }
    return s;
  }
  // sum_k |a_k| over the first D.
  template <std::size_t D>
  [[nodiscard]] double Slope() const {
    double s = 0.0;
    for (std::size_t k = 0; k < D; ++k) {
      s += std::fabs(a[k]);
    }
    return s;
  }
};

// The smallest rho = |det| / L^(D-1) and the largest shape factor L / rho
// of the cells of m, from the stored corners in long double.
struct Resolution {
  Real rho = 0;
  Real shape = 0;
};

template <std::size_t D>
Resolution ResolutionOf(const UnstructuredMesh<D>& m) {
  Resolution r;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    const std::array<GeometryPoint<D>, D + 1> x = Corners<D>(m, c);
    Real longest = 0;
    for (std::size_t i = 0; i <= D; ++i) {
      for (std::size_t j = i + 1; j <= D; ++j) {
        Real s = 0;
        for (std::size_t k = 0; k < D; ++k) {
          const Real d =
              static_cast<Real>(x[j][k]) - static_cast<Real>(x[i][k]);
          s += d * d;
        }
        longest = std::fmax(longest, std::sqrt(s));
      }
    }
    Real det = SimplexMeasureL<D>(x) * (D == 3 ? 6 : static_cast<Real>(D));
    Real power = 1;
    for (std::size_t k = 1; k < D; ++k) {
      power *= longest;
    }
    const Real rho = det / power;
    r.rho = c == 0 ? rho : std::fmin(r.rho, rho);
    r.shape = std::fmax(r.shape, longest / rho);
  }
  return r;
}

// The conservation tolerances of the claims (adapt_transfer.h, bound 6),
// relative to sum |q| |c|: a refinement (l + 1) 2^-48 M / rho_min, a
// coarsening 2^-46 sigma + 2^-50, over the cells of both meshes.
template <std::size_t D>
double RefineConservation(const UnstructuredMesh<D>& old,
                          const UnstructuredMesh<D>& now, double big,
                          int level) {
  const Real rho =
      std::fmin(ResolutionOf<D>(old).rho, ResolutionOf<D>(now).rho);
  return static_cast<double>(level + 1) * 0x1p-48 *
         static_cast<double>(static_cast<Real>(big) / rho);
}

template <std::size_t D>
double CoarsenConservation(const UnstructuredMesh<D>& old,
                           const UnstructuredMesh<D>& now) {
  const Real shape =
      std::fmax(ResolutionOf<D>(old).shape, ResolutionOf<D>(now).shape);
  return (0x1p-46 * static_cast<double>(shape)) + 0x1p-50;
}

// The reproduction tolerance of the claims: (l + 1) 2^-53 M |a|_1 +
// (n + 1) 2^-50 F, F = |f0| + M |a|_1, for the maximum cell level l and n
// transfers applied.
template <std::size_t D>
double ReproductionTolerance(const LinearField& f, double big, int level,
                             int transfers) {
  const double slope = f.Slope<D>();
  const double scale = std::fabs(f.f0) + (big * slope);
  return (static_cast<double>(level + 1) * 0x1p-53 * big * slope) +
         (static_cast<double>(transfers + 1) * 0x1p-50 * scale);
}

// The vertices and cells of the box mesh of [0, 2]^D (D = 2, 3) with two
// cells per axis, its coordinates 0, 1, 2 mapped to 0.1, 0.3, 0.7; for
// D = 1 the mesh of [0, 1] with h = 0.1 (vertices k / 10).
template <std::size_t D>
UnstructuredMesh<D> NonDyadicMesh(CellType type) {
  std::vector<double> x;
  std::vector<index_t> c;
  if constexpr (D == 1) {
    for (int k = 0; k <= 10; ++k) {
      x.push_back(static_cast<double>(k) / 10.0);
      if (k < 10) {
        c.insert(c.end(), {k, k + 1});
      }
    }
  } else {
    GeometryPoint<D> lo{};
    GeometryPoint<D> hi{};
    std::array<extent_t, D> n{};
    for (std::size_t k = 0; k < D; ++k) {
      hi[k] = 2.0;
      n[k] = 2;
    }
    const Result<UnstructuredMesh<D>> box = MakeBoxMesh<D>(lo, hi, n, type);
    if (!box.ok()) {
      return UnstructuredMesh<D>{};
    }
    for (index_t v = 0; v < box->vertex_count(); ++v) {
      for (const double y : box->Vertex(v)) {
        double mapped = 0.7;
        if (y == 0.0) {
          mapped = 0.1;
        } else if (y == 1.0) {
          mapped = 0.3;
        }
        x.push_back(mapped);
      }
    }
    for (index_t e = 0; e < box->cell_count(); ++e) {
      for (int j = 0; j <= static_cast<int>(D); ++j) {
        c.push_back(box->CellVertex(e, j));
      }
    }
  }
  Result<UnstructuredMesh<D>> m = MakeUnstructuredMesh<D>(type, x, c);
  return m.ok() ? std::move(*m) : UnstructuredMesh<D>{};
}

}  // namespace imce::adapt_test

#endif  // IMCE_KERNELS_MESH_ADAPT_TESTS_ADAPT_TEST_SUPPORT_H_
