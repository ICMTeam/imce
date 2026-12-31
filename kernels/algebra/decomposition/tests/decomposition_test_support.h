// SPDX-License-Identifier: Apache-2.0
// Shared by the tests of kernels/algebra/decomposition: CSR matrices from
// entry lists, the model problems (finite differences on tensor grids,
// P1 finite elements on box meshes split into substructures), dense
// reference computations in long double written from the definitions, and
// pseudo-random vectors. Nothing here calls the code under test except
// where a test passes its result in.
#ifndef IMCE_KERNELS_ALGEBRA_DECOMPOSITION_TESTS_DECOMPOSITION_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_DECOMPOSITION_TESTS_DECOMPOSITION_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/substructuring.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce::decomposition_test {

using Dense = std::vector<long double>;  // row-major n x n

inline Array<double, 1> HostVector(const std::vector<double>& values) {
  Result<Array<double, 1>> made = CreateArray<double, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(made.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    made->view()(static_cast<index_t>(i)) = values[i];
  }
  return std::move(made).value();
}

inline std::vector<double> Values(const Array<double, 1>& a) {
  std::vector<double> out(static_cast<std::size_t>(a.extents().extent(0)));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = a.view()(static_cast<index_t>(i));
  }
  return out;
}

template <class T>
Array<T, 1> HostArrayOf(const std::vector<T>& values) {
  Result<Array<T, 1>> made = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(made.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    made->view()(static_cast<index_t>(i)) = values[i];
  }
  return std::move(made).value();
}

// A CSR matrix from (row, col) -> value (entries summed; order free).
using Entries = std::map<std::pair<index_t, index_t>, double>;

inline CsrMatrix<double> Csr(index_t n, const Entries& e) {
  std::vector<index_t> offsets(static_cast<std::size_t>(n) + 1, 0);
  std::vector<index_t> columns;
  std::vector<double> values;
  for (const auto& [rc, v] : e) {
    ++offsets[static_cast<std::size_t>(rc.first) + 1];
    columns.push_back(rc.second);
    values.push_back(v);
  }
  for (std::size_t i = 1; i < offsets.size(); ++i) {
    offsets[i] += offsets[i - 1];
  }
  Array<index_t, 1> o = HostArrayOf(offsets);
  Array<index_t, 1> c = HostArrayOf(columns);
  Array<double, 1> v = HostArrayOf(values);
  Result<CsrMatrix<double>> made = MakeCsr<double>(n, n, o, c, v);
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

inline Dense ToDense(const CsrMatrix<double>& a) {
  const index_t n = a.rows();
  Dense d(static_cast<std::size_t>(n * n), 0.0L);
  if (n == 0) {
    return d;
  }
  const index_t* o = a.row_offsets().data();
  const index_t* c = a.col_indices().data();
  const double* v = a.values().data();
  for (index_t i = 0; i < n; ++i) {
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      d[static_cast<std::size_t>((i * n) + c[k])] = v[k];
    }
  }
  return d;
}

inline Entries EntriesOf(const CsrMatrix<double>& a) {
  Entries e;
  const index_t n = a.rows();
  if (n == 0) {
    return e;
  }
  const index_t* o = a.row_offsets().data();
  const index_t* c = a.col_indices().data();
  const double* v = a.values().data();
  for (index_t i = 0; i < n; ++i) {
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      e[{i, c[k]}] = v[k];
    }
  }
  return e;
}

// Every stored number of a CSR matrix, the values by their bits: shape,
// rows, columns, offsets, column indices and values, for bitwise
// comparisons of a matrix before and after a call.
inline std::vector<std::uint64_t> CsrBits(const CsrMatrix<double>& a) {
  std::vector<std::uint64_t> out = {static_cast<std::uint64_t>(a.rows()),
                                    static_cast<std::uint64_t>(a.cols())};
  // The views' own lengths: a zero-row matrix may store one offset.
  const auto o = a.row_offsets();
  const auto c = a.col_indices();
  const auto v = a.values();
  out.push_back(static_cast<std::uint64_t>(o.extent(0)));
  for (index_t i = 0; i < o.extent(0); ++i) {
    out.push_back(static_cast<std::uint64_t>(o(i)));
  }
  out.push_back(static_cast<std::uint64_t>(c.extent(0)));
  for (index_t k = 0; k < c.extent(0); ++k) {
    out.push_back(static_cast<std::uint64_t>(c(k)));
  }
  out.push_back(static_cast<std::uint64_t>(v.extent(0)));
  for (index_t k = 0; k < v.extent(0); ++k) {
    out.push_back(std::bit_cast<std::uint64_t>(v(k)));
  }
  return out;
}

// The anchoring margin of substructures (substructuring.h), evaluated by
// the test in long double: r = max_i |sum_j k_ij| / max_i sum_j |k_ij|,
// tau_lo = 64 min(m, 2^16) u (m the most stored entries of a row),
// tau_hi = 2^-26.
struct Anchoring {
  long double r = 0.0L;
  long double tau_lo = 0.0L;
};

inline Anchoring AnchoringOf(const CsrMatrix<double>& a) {
  Anchoring out;
  long double sums = 0.0L;
  long double norm = 0.0L;
  index_t m = 0;
  for (index_t i = 0; i < a.rows(); ++i) {
    const index_t* o = a.row_offsets().data();
    const double* v = a.values().data();
    long double sum = 0.0L;
    long double size = 0.0L;
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      sum += v[k];
      size += std::fabs(static_cast<long double>(v[k]));
    }
    sums = std::max(sums, std::fabs(sum));
    norm = std::max(norm, size);
    m = std::max(m, o[i + 1] - o[i]);
  }
  out.r = norm == 0.0L ? 0.0L : sums / norm;
  out.tau_lo = 64.0L * static_cast<long double>(std::min(m, index_t{1} << 16)) *
               std::ldexp(1.0L, -53);
  return out;
}

inline constexpr long double kAnchoredBound = 0x1p-26L;

// The class of each substructure with a margin of 16 on its side of the
// band (the fixtures stay clear of the thresholds): 1 floating, 0
// anchored, -1 when r_s is within a factor 16 of the band or inside it.
inline std::vector<int> ClassesOf(const std::vector<Substructure>& subs) {
  std::vector<int> out;
  out.reserve(subs.size());
  for (const Substructure& s : subs) {
    const Anchoring a = AnchoringOf(s.matrix);
    if (a.r <= a.tau_lo / 16.0L) {
      out.push_back(1);
    } else if (a.r >= 16.0L * kAnchoredBound) {
      out.push_back(0);
    } else {
      out.push_back(-1);
    }
  }
  return out;
}

// The classes of a substructuring as ClassesOf() writes them.
inline std::vector<int> FloatingOf(const Substructuring& s) {
  std::vector<int> out(static_cast<std::size_t>(s.subdomains()));
  for (index_t i = 0; i < s.subdomains(); ++i) {
    out[static_cast<std::size_t>(i)] = s.floating(i) ? 1 : 0;
  }
  return out;
}

// The finite-difference Laplacian (2d on the diagonal, -1 per neighbour;
// unscaled) on N_0 x ... interior points with zero Dirichlet values,
// point (i0, i1, i2) numbered i0 + N0 (i1 + N1 i2). With `coefficient`,
// the face between two points (and towards the boundary) carries the
// coefficient of its midpoint (face-midpoint finite differences on the
// unit cube, h = 1 / (N + 1)); the matrix is exactly symmetric.
template <class Coefficient>
Entries GridLaplacian(const std::vector<index_t>& points,
                      const Coefficient& coefficient) {
  const std::size_t d = points.size();
  index_t n = 1;
  for (const index_t p : points) {
    n *= p;
  }
  Entries e;
  for (index_t i = 0; i < n; ++i) {
    std::array<index_t, 3> c{0, 0, 0};
    index_t rest = i;
    for (std::size_t k = 0; k < d; ++k) {
      c[k] = rest % points[k];
      rest /= points[k];
    }
    index_t stride = 1;
    for (std::size_t k = 0; k < d; ++k) {
      for (const int side : {-1, 1}) {
        std::array<double, 3> mid{0.5, 0.5, 0.5};
        for (std::size_t j = 0; j < d; ++j) {
          mid[j] = (static_cast<double>(c[j]) + 1.0) /
                   static_cast<double>(points[j] + 1);
        }
        // The face at (2 c_k + 2 + side) / (2 (N_k + 1)): one rounding of
        // an exact quotient, the same from both of its points, so the
        // matrix is exactly symmetric.
        mid[k] = static_cast<double>((2 * c[k]) + 2 + side) /
                 static_cast<double>(2 * (points[k] + 1));
        const double w = coefficient(mid);
        e[{i, i}] += w;
        const index_t ck = c[k] + side;
        if (ck >= 0 && ck < points[k]) {
          e[{i, i + (side * stride)}] -= w;
        }
      }
      stride *= points[k];
    }
  }
  return e;
}

inline Entries GridLaplacian(const std::vector<index_t>& points) {
  return GridLaplacian(points,
                       [](const std::array<double, 3>&) { return 1.0; });
}

// P1 finite elements of -div(c grad u) = f on the unit square or cube
// with zero Dirichlet values, on a box mesh of M cells per axis
// (triangles or Kuhn tetrahedra), split into substructures by the cells:
// grid cell (g0, g1, g2) belongs to the box floor(g_k p / M). The unknowns
// are the interior vertices, in vertex order.
struct FeProblem {
  index_t n = 0;
  std::vector<Substructure> subs;
  Entries assembled;             // the test's own assembly
  std::vector<index_t> unknown;  // per mesh vertex: unknown or -1
};

// The gradients of the barycentric functions of the simplex x and its
// volume (long double; the edge matrix inverted by Gauss-Jordan).
template <std::size_t Dim>
struct Element {
  std::array<std::array<long double, Dim>, Dim + 1> grad{};
  long double volume = 0.0L;
};

template <std::size_t Dim>
Element<Dim> ElementOf(const std::array<GeometryPoint<Dim>, Dim + 1>& x) {
  // m = [J | I], J the edge matrix x_{s+1} - x_0 by columns.
  std::array<std::array<long double, 2 * Dim>, Dim> m{};
  for (std::size_t r = 0; r < Dim; ++r) {
    for (std::size_t s = 0; s < Dim; ++s) {
      m[r][s] = static_cast<long double>(x[s + 1][r]) - x[0][r];
    }
    m[r][Dim + r] = 1.0L;
  }
  long double det = 1.0L;
  for (std::size_t col = 0; col < Dim; ++col) {
    std::size_t piv = col;
    for (std::size_t r = col; r < Dim; ++r) {
      if (std::fabs(m[r][col]) > std::fabs(m[piv][col])) {
        piv = r;
      }
    }
    if (piv != col) {
      std::swap(m[piv], m[col]);
      det = -det;
    }
    det *= m[col][col];
    const long double pv = m[col][col];
    for (long double& e : m[col]) {
      e /= pv;
    }
    for (std::size_t r = 0; r < Dim; ++r) {
      if (r != col) {
        const long double f = m[r][col];
        for (std::size_t s = 0; s < 2 * Dim; ++s) {
          m[r][s] -= f * m[col][s];
        }
      }
    }
  }
  // lambda_j = (J^{-1} (x - x0))_{j-1}, lambda_0 = 1 - sum.
  Element<Dim> e;
  for (std::size_t j = 1; j <= Dim; ++j) {
    for (std::size_t a = 0; a < Dim; ++a) {
      e.grad[j][a] = m[j - 1][Dim + a];
      e.grad[0][a] -= m[j - 1][Dim + a];
    }
  }
  e.volume = std::fabs(det);
  for (std::size_t a = 2; a <= Dim; ++a) {
    e.volume /= static_cast<long double>(a);
  }
  return e;
}

// Marks the interior vertices of `mesh` as the unknowns 0, 1, ...
template <std::size_t Dim>
void MarkUnknowns(const UnstructuredMesh<Dim>& mesh, FeProblem& p) {
  const index_t nv = mesh.vertex_count();
  p.unknown.assign(static_cast<std::size_t>(nv), -1);
  for (index_t v = 0; v < nv; ++v) {
    const GeometryPoint<Dim> x = mesh.Vertex(v);
    bool boundary = false;
    for (std::size_t a = 0; a < Dim; ++a) {
      boundary = boundary || x[a] == 0.0 || x[a] == 1.0;
    }
    if (!boundary) {
      p.unknown[static_cast<std::size_t>(v)] = p.n++;
    }
  }
}

// The box of cell c of a box mesh with `cells` grid cells per direction,
// k simplices per grid cell and `parts` boxes per direction.
template <std::size_t Dim>
index_t BoxOf(index_t c, index_t k, extent_t cells, index_t parts) {
  index_t g = c / k;
  index_t box = 0;
  index_t stride = 1;
  for (std::size_t a = 0; a < Dim; ++a) {
    box += stride * (((g % cells) * parts) / cells);
    g /= cells;
    stride *= parts;
  }
  return box;
}

// Appends the substructure of each nonempty local matrix (global indices)
// to p.subs, its unknowns sorted.
inline void AddSubstructures(const std::vector<Entries>& local, FeProblem& p) {
  for (const Entries& e : local) {
    std::vector<index_t> globals;
    globals.reserve(e.size());
    for (const auto& [rc, v] : e) {
      globals.push_back(rc.first);
    }
    std::sort(globals.begin(), globals.end());
    globals.erase(std::unique(globals.begin(), globals.end()), globals.end());
    if (globals.empty()) {
      continue;
    }
    std::map<index_t, index_t> where;
    for (std::size_t q = 0; q < globals.size(); ++q) {
      where[globals[q]] = static_cast<index_t>(q);
    }
    Entries l;
    for (const auto& [rc, v] : e) {
      l[{where[rc.first], where[rc.second]}] = v;
    }
    Substructure s;
    s.matrix = Csr(static_cast<index_t>(globals.size()), l);
    s.unknowns = globals;
    p.subs.push_back(std::move(s));
  }
}

template <std::size_t Dim, class Coefficient>
FeProblem FiniteElements(extent_t cells, index_t parts,
                         const Coefficient& coefficient) {
  GeometryPoint<Dim> lower{};
  GeometryPoint<Dim> upper{};
  std::array<extent_t, Dim> count{};
  for (std::size_t a = 0; a < Dim; ++a) {
    lower[a] = 0.0;
    upper[a] = 1.0;
    count[a] = cells;
  }
  const CellType type = Dim == 2 ? CellType::kTriangle : CellType::kTetrahedron;
  Result<UnstructuredMesh<Dim>> mesh =
      MakeBoxMesh<Dim>(lower, upper, count, type);
  EXPECT_TRUE(mesh.ok());
  FeProblem p;
  MarkUnknowns(*mesh, p);
  index_t boxes = 1;
  for (std::size_t a = 0; a < Dim; ++a) {
    boxes *= parts;
  }
  std::vector<Entries> local(static_cast<std::size_t>(boxes));
  const index_t k = Dim == 2 ? 2 : 6;  // simplices per grid cell
  for (index_t c = 0; c < mesh->cell_count(); ++c) {
    const index_t box = BoxOf<Dim>(c, k, cells, parts);
    std::array<GeometryPoint<Dim>, Dim + 1> x;
    std::array<index_t, Dim + 1> u{};
    std::array<double, 3> centroid{0.0, 0.0, 0.0};
    for (std::size_t j = 0; j <= Dim; ++j) {
      const index_t v = mesh->CellVertex(c, static_cast<int>(j));
      x[j] = mesh->Vertex(v);
      u[j] = p.unknown[static_cast<std::size_t>(v)];
      for (std::size_t a = 0; a < Dim; ++a) {
        centroid[a] += x[j][a] / static_cast<double>(Dim + 1);
      }
    }
    const Element<Dim> el = ElementOf<Dim>(x);
    const long double w = coefficient(centroid) * el.volume;
    for (std::size_t i = 0; i <= Dim; ++i) {
      for (std::size_t j = 0; j <= Dim; ++j) {
        if (u[i] < 0 || u[j] < 0) {
          continue;
        }
        long double dot = 0.0L;
        for (std::size_t a = 0; a < Dim; ++a) {
          dot += el.grad[i][a] * el.grad[j][a];
        }
        const auto v = static_cast<double>(w * dot);
        local[static_cast<std::size_t>(box)][{u[i], u[j]}] += v;
        p.assembled[{u[i], u[j]}] += v;
      }
    }
  }
  AddSubstructures(local, p);
  return p;
}

template <std::size_t Dim>
FeProblem FiniteElements(extent_t cells, index_t parts) {
  return FiniteElements<Dim>(cells, parts,
                             [](const std::array<double, 3>&) { return 1.0; });
}

// The largest |a_i|; NaN when an entry is not finite, so that every
// comparison with the result fails.
inline long double MaxAbs(const Dense& a) {
  long double m = 0.0L;
  for (const long double v : a) {
    if (!std::isfinite(v)) {
      return std::numeric_limits<long double>::quiet_NaN();
    }
    m = std::max(m, std::fabs(v));
  }
  return m;
}

// The largest |a_i - b_i|; NaN when an entry of either is not finite.
inline long double MaxDiff(const Dense& a, const Dense& b) {
  EXPECT_EQ(a.size(), b.size());
  long double m = 0.0L;
  for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) {
      return std::numeric_limits<long double>::quiet_NaN();
    }
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

// The largest |a_ij - a_ji| of the n x n matrix a; NaN when an entry is not
// finite.
inline long double Asymmetry(const Dense& a, std::size_t n) {
  long double m = 0.0L;
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      const long double u = a[(i * n) + j];
      const long double v = a[(j * n) + i];
      if (!std::isfinite(u) || !std::isfinite(v)) {
        return std::numeric_limits<long double>::quiet_NaN();
      }
      m = std::max(m, std::fabs(u - v));
    }
  }
  return m;
}

// x = A^{-1} b by Gaussian elimination with partial pivoting in long double.
inline std::vector<long double> DenseSolve(Dense a,
                                           std::vector<long double> b) {
  const std::size_t n = b.size();
  for (std::size_t k = 0; k < n; ++k) {
    std::size_t piv = k;
    for (std::size_t i = k + 1; i < n; ++i) {
      if (std::fabs(a[(i * n) + k]) > std::fabs(a[(piv * n) + k])) {
        piv = i;
      }
    }
    if (piv != k) {
      for (std::size_t j = 0; j < n; ++j) {
        std::swap(a[(k * n) + j], a[(piv * n) + j]);
      }
      std::swap(b[k], b[piv]);
    }
    for (std::size_t i = k + 1; i < n; ++i) {
      const long double f = a[(i * n) + k] / a[(k * n) + k];
      for (std::size_t j = k; j < n; ++j) {
        a[(i * n) + j] -= f * a[(k * n) + j];
      }
      b[i] -= f * b[k];
    }
  }
  for (std::size_t i = n; i-- > 0;) {
    long double s = b[i];
    for (std::size_t j = i + 1; j < n; ++j) {
      s -= a[(i * n) + j] * b[j];
    }
    b[i] = s / a[(i * n) + i];
  }
  return b;
}

// The inverse of a dense matrix (column by column).
inline Dense DenseInverse(const Dense& a, std::size_t n) {
  Dense inv(n * n);
  for (std::size_t j = 0; j < n; ++j) {
    std::vector<long double> e(n, 0.0L);
    e[j] = 1.0L;
    const std::vector<long double> c = DenseSolve(a, e);
    for (std::size_t i = 0; i < n; ++i) {
      inv[(i * n) + j] = c[i];
    }
  }
  return inv;
}

inline Dense Multiply(const Dense& a, const Dense& b, std::size_t n) {
  Dense c(n * n, 0.0L);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t k = 0; k < n; ++k) {
      const long double v = a[(i * n) + k];
      if (v != 0.0L) {
        for (std::size_t j = 0; j < n; ++j) {
          c[(i * n) + j] += v * b[(k * n) + j];
        }
      }
    }
  }
  return c;
}

// Whether a symmetric matrix has a Cholesky factorisation with every pivot
// positive (in long double).
inline bool PositiveDefinite(Dense a, std::size_t n) {
  for (std::size_t k = 0; k < n; ++k) {
    long double d = a[(k * n) + k];
    for (std::size_t j = 0; j < k; ++j) {
      d -= a[(k * n) + j] * a[(k * n) + j];
    }
    if (!(d > 0.0L)) {
      return false;
    }
    const long double r = std::sqrt(d);
    a[(k * n) + k] = r;
    for (std::size_t i = k + 1; i < n; ++i) {
      long double s = a[(i * n) + k];
      for (std::size_t j = 0; j < k; ++j) {
        s -= a[(i * n) + j] * a[(k * n) + j];
      }
      a[(i * n) + k] = s / r;
    }
  }
  return true;
}

// Pseudo-random values in [-1, 1) (a 64-bit linear congruential sequence).
inline std::vector<double> RandomVector(std::size_t n, std::uint64_t seed) {
  std::vector<double> v(n);
  std::uint64_t s = seed;
  for (double& x : v) {
    s = (s * 6364136223846793005ULL) + 1442695040888963407ULL;
    x = (static_cast<double>(s >> 11) * 0x1p-52) - 1.0;
  }
  return v;
}

// ||b - A x||_2 in long double.
inline long double Residual(const Entries& a, const std::vector<double>& b,
                            const std::vector<double>& x) {
  std::vector<long double> r(b.begin(), b.end());
  for (const auto& [rc, v] : a) {
    r[static_cast<std::size_t>(rc.first)] -=
        static_cast<long double>(v) * x[static_cast<std::size_t>(rc.second)];
  }
  long double s = 0.0L;
  for (const long double e : r) {
    s += e * e;
  }
  return std::sqrt(s);
}

inline long double Norm(const std::vector<double>& v) {
  long double s = 0.0L;
  for (const double e : v) {
    s += static_cast<long double>(e) * e;
  }
  return std::sqrt(s);
}

}  // namespace imce::decomposition_test

#endif  // IMCE_KERNELS_ALGEBRA_DECOMPOSITION_TESTS_DECOMPOSITION_TEST_SUPPORT_H_
