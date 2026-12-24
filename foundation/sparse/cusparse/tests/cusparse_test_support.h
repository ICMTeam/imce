// SPDX-License-Identifier: Apache-2.0
// Support of the tests of the cuSPARSE provider (CTX-F-FACTOR A3): the
// build flags, NaN, the reference arithmetic in long double, pseudo-random
// sparse matrices, vectors and diagonally dominant triangles, and runners
// that call either sparse_blas.h (the IMCE kernels) or sparse_cusparse.h on
// device copies of the same host data. The generator, the arrays and the
// scalar types are those of foundation/sparse's tests
// (sparse_test_support.h).
#ifndef IMCE_FOUNDATION_SPARSE_CUSPARSE_TESTS_CUSPARSE_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_SPARSE_CUSPARSE_TESTS_CUSPARSE_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_cusparse.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_cusparse_test {

using internal_sparse_test::Generator;
using internal_sparse_test::HostArray;
using internal_sparse_test::kComplex;
using internal_sparse_test::kDeviceBuild;
using internal_sparse_test::Placed;

#ifdef IMCE_SPARSE_REQUIRE_CUSPARSE
inline constexpr bool kCusparseBuild = true;
#else
inline constexpr bool kCusparseBuild = false;
#endif

// Whether the provider runs in this build: the device and cuSPARSE.
inline constexpr bool kProviderRuns = kDeviceBuild && kCusparseBuild;

// The code of a call that passes the checks of sparse_blas.h with device
// operands, in this build.
inline ErrorCode DeviceCode() {
  return kCusparseBuild ? ErrorCode::kOk : ErrorCode::kUnavailable;
}

// The code of a call that passes the checks with host operands.
inline ErrorCode HostCode() {
  return kCusparseBuild ? ErrorCode::kMemoryAccess : ErrorCode::kUnavailable;
}

template <class T>
using Real = std::conditional_t<std::is_same_v<T, float> ||
                                    std::is_same_v<T, Complex<float>>,
                                float, double>;

// NaN in every component.
template <class T>
T Nan() {
  const Real<T> nan = std::numeric_limits<Real<T>>::quiet_NaN();
  if constexpr (kComplex<T>) {
    return T(nan, nan);
  } else {
    return nan;
  }
}

template <class T>
bool AllNan(T value) {
  if constexpr (kComplex<T>) {
    return std::isnan(value.real()) && std::isnan(value.imag());
  } else {
    return std::isnan(value);
  }
}

// Exact equality of every component (NaN equal to NaN).
template <class T>
bool Same(T a, T b) {
  if constexpr (kComplex<T>) {
    return Same(a.real(), b.real()) && Same(a.imag(), b.imag());
  } else {
    return (std::isnan(a) && std::isnan(b)) || a == b;
  }
}

// A complex number in long double: the reference arithmetic.
struct Wide {
  long double re = 0;
  long double im = 0;
  friend Wide operator+(Wide a, Wide b) { return {a.re + b.re, a.im + b.im}; }
  friend Wide operator-(Wide a, Wide b) { return {a.re - b.re, a.im - b.im}; }
  friend Wide operator*(Wide a, Wide b) {
    return {(a.re * b.re) - (a.im * b.im), (a.re * b.im) + (a.im * b.re)};
  }
  friend Wide operator/(Wide a, Wide b) {
    const long double d = (b.re * b.re) + (b.im * b.im);
    return {((a.re * b.re) + (a.im * b.im)) / d,
            ((a.im * b.re) - (a.re * b.im)) / d};
  }
};

inline long double Abs(Wide a) { return std::hypot(a.re, a.im); }

template <class T>
Wide WideOf(T v) {
  if constexpr (kComplex<T>) {
    return {static_cast<long double>(v.real()),
            static_cast<long double>(v.imag())};
  } else {
    return {static_cast<long double>(v), 0};
  }
}

// gamma_k = k u / (1 - k u), u the unit roundoff of the real type of T.
template <class T>
long double Gamma(index_t k) {
  const long double u =
      static_cast<long double>(std::numeric_limits<Real<T>>::epsilon()) / 2;
  const long double ku = static_cast<long double>(k) * u;
  EXPECT_LT(ku, 0.5L);
  return ku / (1 - ku);
}

// A value in [-1, 1] (both parts for a complex type), rounded to T.
template <class T>
T RandomValue(Generator& g) {
  using R = Real<T>;
  const auto part = [&] { return static_cast<R>((2 * g.Unit()) - 1); };
  if constexpr (kComplex<T>) {
    const R re = part();
    return T(re, part());
  } else {
    return part();
  }
}

template <class T>
std::vector<T> RandomValues(Generator& g, index_t n) {
  std::vector<T> v;
  v.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    v.push_back(RandomValue<T>(g));
  }
  return v;
}

// A sparse matrix with T values: entries sorted by row, then column.
template <class T>
struct Sparse {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<index_t> offsets;
  std::vector<index_t> indices;
  std::vector<T> values;

  [[nodiscard]] CsrMatrix<T> Make(MemorySpace space) const {
    Array<index_t, 1> o = HostArray(offsets);
    Array<index_t, 1> c = HostArray(indices);
    Array<T, 1> v = HostArray(values);
    Result<CsrMatrix<T>> made = MakeCsr<T>(rows, cols, o, c, v);
    EXPECT_TRUE(made.ok()) << made.status().message();
    Result<CsrMatrix<T>> placed = ToSpace(*made, space);
    EXPECT_TRUE(placed.ok()) << placed.status().message();
    return std::move(placed).value();
  }
};

template <class T>
Sparse<T> RandomSparse(Generator& g, index_t m, index_t n, double density) {
  Sparse<T> s{m, n, {0}, {}, {}};
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      if (g.Unit() < density) {
        s.indices.push_back(j);
        s.values.push_back(RandomValue<T>(g));
      }
    }
    s.offsets.push_back(static_cast<index_t>(s.indices.size()));
  }
  return s;
}

// A random n x n triangle, diagonally dominant so that its solution is
// well conditioned: |t_rr| = 1 + the sum of the moduli of the row's strict
// entries, with a random sign or phase; for a unit diagonal the strict
// entries of a row are scaled to moduli summing to at most 0.49 (and the
// stored diagonal, which must not be used, is still 1 + that sum). Entries
// of the other triangle are stored too, with random values the solve must
// not use.
template <class T>
Sparse<T> RandomTriangle(Generator& g, index_t n, bool lower, bool unit) {
  using R = Real<T>;
  Sparse<T> s{n, n, {0}, {}, {}};
  for (index_t i = 0; i < n; ++i) {
    long double row_sum = 0;
    std::vector<std::pair<index_t, T>> row;
    for (index_t j = 0; j < n; ++j) {
      const bool inside = lower ? j < i : j > i;
      if (j != i && g.Unit() < (inside ? 0.08 : 0.03)) {
        const T v = RandomValue<T>(g);
        row.emplace_back(j, v);
        row_sum += inside ? Abs(WideOf(v)) : 0;
      }
    }
    if (unit && row_sum > 0.49L) {
      const R scale = static_cast<R>(0.49L / row_sum);
      row_sum = 0;
      for (auto& [j, v] : row) {
        if (lower ? j < i : j > i) {
          v = v * scale;
          row_sum += Abs(WideOf(v));
        }
      }
    }
    const R magnitude = static_cast<R>(1 + row_sum);
    T d;
    if constexpr (kComplex<T>) {
      const double angle = 6.283185307179586 * g.Unit();
      d = T(static_cast<R>(magnitude * std::cos(angle)),
            static_cast<R>(magnitude * std::sin(angle)));
    } else {
      d = g.Unit() < 0.5 ? -magnitude : magnitude;
    }
    row.emplace_back(i, d);
    std::sort(row.begin(), row.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [j, v] : row) {
      s.indices.push_back(j);
      s.values.push_back(v);
    }
    s.offsets.push_back(static_cast<index_t>(s.indices.size()));
  }
  return s;
}

// The routines compared: the IMCE kernels of sparse_blas.h or cuSPARSE.
enum class Which : std::uint8_t { kImce, kCusparse };

// Runs y <- alpha A x + beta y on device copies and returns y on the host.
template <class T>
std::vector<T> RunMv(Which which, T alpha, const Sparse<T>& a,
                     const std::vector<T>& x, T beta,
                     const std::vector<T>& y0) {
  const CsrMatrix<T> matrix = a.Make(MemorySpace::kDevice);
  Array<T, 1> xd = Placed(HostArray(x), MemorySpace::kDevice);
  Array<T, 1> yd = Placed(HostArray(y0), MemorySpace::kDevice);
  if (which == Which::kImce) {
    EXPECT_TRUE(SparseMv(alpha, matrix, xd.view(), beta, yd.view()).ok());
    EXPECT_TRUE(Fence(MemorySpace::kDevice).ok());
  } else {
    const Status s = CusparseMv(alpha, matrix, xd.view(), beta, yd.view());
    EXPECT_TRUE(s.ok()) << s.message();
  }
  return internal_sparse_test::FetchArray(yd);
}

// A host n x p matrix from its columns, in the left or right layout.
template <class T>
Array<T, 2> HostMatrix(const std::vector<std::vector<T>>& columns, index_t n,
                       bool right) {
  const auto p = static_cast<index_t>(columns.size());
  Result<Array<T, 2>> h =
      right ? CreateArray<T>(MemorySpace::kHost, *MakeExtents(n, p),
                             LayoutRight{})
            : CreateArray<T>(MemorySpace::kHost, *MakeExtents(n, p));
  EXPECT_TRUE(h.ok());
  for (index_t j = 0; j < p; ++j) {
    for (index_t i = 0; i < n; ++i) {
      h->view()(i, j) =
          columns[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)];
    }
  }
  return std::move(h).value();
}

// Runs C <- alpha A B + beta C on device copies (B and C in the left or
// right layout) and returns C on the host, column by column.
template <class T>
std::vector<T> RunMm(Which which, T alpha, const Sparse<T>& a,
                     const std::vector<std::vector<T>>& b, T beta,
                     const std::vector<std::vector<T>>& c0, bool right) {
  const CsrMatrix<T> matrix = a.Make(MemorySpace::kDevice);
  Array<T, 2> bd = Placed(HostMatrix(b, a.cols, right), MemorySpace::kDevice);
  Array<T, 2> cd = Placed(HostMatrix(c0, a.rows, right), MemorySpace::kDevice);
  if (which == Which::kImce) {
    EXPECT_TRUE(SparseMm(alpha, matrix, bd.view(), beta, cd.view()).ok());
    EXPECT_TRUE(Fence(MemorySpace::kDevice).ok());
  } else {
    const Status s = CusparseMm(alpha, matrix, bd.view(), beta, cd.view());
    EXPECT_TRUE(s.ok()) << s.message();
  }
  return internal_sparse_test::FetchArray(cd);
}

// Solves the triangle on device copies and returns x on the host.
template <class T>
std::vector<T> RunSolve(Which which, bool lower, bool unit, T alpha,
                        const Sparse<T>& t, const std::vector<T>& b) {
  const CsrMatrix<T> matrix = t.Make(MemorySpace::kDevice);
  Array<T, 1> bd = Placed(HostArray(b), MemorySpace::kDevice);
  Array<T, 1> xd = Placed(HostArray(std::vector<T>(b.size(), Nan<T>())),
                          MemorySpace::kDevice);
  const SparseTriangle triangle =
      lower ? SparseTriangle::kLower : SparseTriangle::kUpper;
  const SparseDiagonal diagonal =
      unit ? SparseDiagonal::kUnit : SparseDiagonal::kNonUnit;
  const Status s = which == Which::kImce
                       ? SparseTriangularSolve(triangle, diagonal, alpha,
                                               matrix, bd.view(), xd.view())
                       : CusparseTriangularSolve(triangle, diagonal, alpha,
                                                 matrix, bd.view(), xd.view());
  EXPECT_TRUE(s.ok()) << s.message();
  return internal_sparse_test::FetchArray(xd);
}

}  // namespace imce::internal_cusparse_test

#endif  // IMCE_FOUNDATION_SPARSE_CUSPARSE_TESTS_CUSPARSE_TEST_SUPPORT_H_
