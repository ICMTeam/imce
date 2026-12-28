// SPDX-License-Identifier: Apache-2.0
// Shared fixtures of the tests of kernels/algebra/direct: dense matrices
// written by hand as rows of small integers, their exact products with
// integer vectors (evaluated in 64-bit integers, so every right-hand side
// is exact in double), host CSR matrices made from those rows, device
// labelled views over host memory (for the refusals, which read nothing)
// and the error measures the tests compare with their tolerances.
#ifndef IMCE_KERNELS_ALGEBRA_DIRECT_TESTS_DIRECT_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_DIRECT_TESTS_DIRECT_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"

namespace imce::direct_test {

using Rows = std::vector<std::vector<double>>;

inline std::size_t At(index_t i) { return static_cast<std::size_t>(i); }

// A column-major copy of a matrix given by rows; owns its storage.
struct Dense {
  index_t m = 0;
  index_t n = 0;
  std::vector<double> data;

  explicit Dense(const Rows& rows)
      : m(static_cast<index_t>(rows.size())),
        n(rows.empty() ? 0 : static_cast<index_t>(rows[0].size())),
        data(At(m * n), 0.0) {
    for (index_t i = 0; i < m; ++i) {
      EXPECT_EQ(static_cast<index_t>(rows[At(i)].size()), n);
      for (index_t j = 0; j < n; ++j) {
        data[At(i + (j * m))] = rows[At(i)][At(j)];
      }
    }
  }
  Dense(index_t rows, index_t cols)
      : m(rows), n(cols), data(At(rows * cols), 0.0) {}

  double& operator()(index_t i, index_t j) { return data[At(i + (j * m))]; }

  [[nodiscard]] ArrayView<double, 2> View(
      MemorySpace space = MemorySpace::kHost) {
    const Layout<2> layout = *MakeLayout(*MakeExtents(m, n), LayoutLeft{});
    const imce::View<double> memory(data.data(), m * n, space);
    return *MakeArrayView(memory, layout);
  }
};

// A contiguous vector view of `v`.
inline ArrayView<double, 1> VectorOf(std::vector<double>& v,
                                     MemorySpace space = MemorySpace::kHost) {
  const auto n = static_cast<index_t>(v.size());
  const Layout<1> layout = *MakeLayout(*MakeExtents(n), LayoutLeft{});
  return *MakeArrayView(imce::View<double>(v.data(), n, space), layout);
}

// A x for integer-valued A and x, evaluated exactly in 64-bit integers.
inline std::vector<double> Product(const Rows& a,
                                   const std::vector<double>& x) {
  std::vector<double> b(a.size(), 0.0);
  for (std::size_t i = 0; i < a.size(); ++i) {
    std::int64_t sum = 0;
    for (std::size_t j = 0; j < x.size(); ++j) {
      sum +=
          static_cast<std::int64_t>(a[i][j]) * static_cast<std::int64_t>(x[j]);
    }
    b[i] = static_cast<double>(sum);
  }
  return b;
}

// A^T y for integer-valued A and y, exactly.
inline std::vector<double> TransposeProduct(const Rows& a,
                                            const std::vector<double>& y) {
  std::vector<double> x(a.empty() ? 0 : a[0].size(), 0.0);
  for (std::size_t j = 0; j < x.size(); ++j) {
    std::int64_t sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      sum +=
          static_cast<std::int64_t>(a[i][j]) * static_cast<std::int64_t>(y[i]);
    }
    x[j] = static_cast<double>(sum);
  }
  return x;
}

// max |got - want| / max |want|; infinity when an element of `got` is not
// finite or the sizes differ.
inline double RelativeError(const std::vector<double>& got,
                            const std::vector<double>& want) {
  if (got.size() != want.size()) {
    return std::numeric_limits<double>::infinity();
  }
  double difference = 0.0;
  double scale = 0.0;
  for (std::size_t i = 0; i < got.size(); ++i) {
    if (!std::isfinite(got[i])) {
      return std::numeric_limits<double>::infinity();
    }
    difference = std::max(difference, std::fabs(got[i] - want[i]));
    scale = std::max(scale, std::fabs(want[i]));
  }
  return scale == 0.0 ? difference : difference / scale;
}

// A host array holding `values`.
template <class T>
Array<T, 1> HostArray(const std::vector<T>& values) {
  Result<Array<T, 1>> made = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(made.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    made->view()(static_cast<index_t>(i)) = values[i];
  }
  return std::move(made).value();
}

// The CSR matrix of `rows`, storing every element that is not zero and,
// at the positions in `explicit_zeros` (row, column), a stored zero.
inline CsrMatrix<double> Csr(
    const Rows& rows,
    const std::vector<std::pair<index_t, index_t>>& explicit_zeros = {}) {
  const auto m = static_cast<index_t>(rows.size());
  const index_t n = rows.empty() ? 0 : static_cast<index_t>(rows[0].size());
  std::vector<index_t> offsets(1, 0);
  std::vector<index_t> cols;
  std::vector<double> values;
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      const bool kept = std::find(explicit_zeros.begin(), explicit_zeros.end(),
                                  std::make_pair(i, j)) != explicit_zeros.end();
      if (rows[At(i)][At(j)] != 0.0 || kept) {
        cols.push_back(j);
        values.push_back(rows[At(i)][At(j)]);
      }
    }
    offsets.push_back(static_cast<index_t>(cols.size()));
  }
  Array<index_t, 1> o = HostArray(offsets);
  Array<index_t, 1> c = HostArray(cols);
  Array<double, 1> v = HostArray(values);
  Result<CsrMatrix<double>> made = MakeCsr<double>(m, n, o, c, v);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

// The k x k grid's 5-point matrix with diagonal `diagonal`, -1 to the
// west and north neighbours and `east` to the east and south ones
// (symmetric when east == -1), unknowns numbered row by row.
inline Rows GridMatrix(index_t k, double diagonal, double east) {
  const index_t n = k * k;
  Rows a(At(n), std::vector<double>(At(n), 0.0));
  for (index_t r = 0; r < k; ++r) {
    for (index_t c = 0; c < k; ++c) {
      const index_t i = (r * k) + c;
      a[At(i)][At(i)] = diagonal;
      if (c > 0) {
        a[At(i)][At(i - 1)] = -1.0;
      }
      if (c + 1 < k) {
        a[At(i)][At(i + 1)] = east;
      }
      if (r > 0) {
        a[At(i)][At(i - k)] = -1.0;
      }
      if (r + 1 < k) {
        a[At(i)][At(i + k)] = east;
      }
    }
  }
  return a;
}

// The n x n arrow matrix: a_00 = 2n, a_ii = 4 (i >= 1), a_0i = 1 and
// a_i0 = `below` (i >= 1), zero elsewhere.
inline Rows ArrowMatrix(index_t n, double below) {
  Rows a(At(n), std::vector<double>(At(n), 0.0));
  for (index_t i = 0; i < n; ++i) {
    a[At(i)][At(i)] = i == 0 ? 2.0 * static_cast<double>(n) : 4.0;
    if (i > 0) {
      a[0][At(i)] = 1.0;
      a[At(i)][0] = below;
    }
  }
  return a;
}

// The integer vector 1, -2, 3, -4, ... of n elements.
inline std::vector<double> Alternating(index_t n) {
  std::vector<double> x(At(n), 0.0);
  for (index_t i = 0; i < n; ++i) {
    x[At(i)] = static_cast<double>(i % 2 == 0 ? i + 1 : -(i + 1));
  }
  return x;
}

// Whether two vectors hold the same bits, element by element (so +0 and
// -0 differ, and NaN equals a NaN of the same bits).
inline bool SameBits(const std::vector<double>& a,
                     const std::vector<double>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::bit_cast<std::uint64_t>(a[i]) !=
        std::bit_cast<std::uint64_t>(b[i])) {
      return false;
    }
  }
  return true;
}

// The normwise backward error ||b - A x||_inf / (||A||_inf ||x||_inf +
// ||b||_inf) of a square system, evaluated in long double (0 when the
// residual is 0), independently of the code under test. A solution or a
// residual with an element that is not finite gives +infinity, checked
// before any comparison (a maximum by comparison skips NaN).
inline long double BackwardError(const Rows& a, const std::vector<double>& x,
                                 const std::vector<double>& b) {
  constexpr long double kInfinity =
      std::numeric_limits<long double>::infinity();
  for (const double v : x) {
    if (!std::isfinite(v)) {
      return kInfinity;
    }
  }
  long double rn = 0.0L;
  long double an = 0.0L;
  long double xn = 0.0L;
  long double bn = 0.0L;
  for (std::size_t i = 0; i < a.size(); ++i) {
    long double r = b[i];
    long double row = 0.0L;
    for (std::size_t j = 0; j < x.size(); ++j) {
      r -= static_cast<long double>(a[i][j]) * x[j];
      row += std::fabs(static_cast<long double>(a[i][j]));
    }
    if (!std::isfinite(r)) {
      return kInfinity;
    }
    rn = std::max(rn, std::fabs(r));
    an = std::max(an, row);
    bn = std::max(bn, std::fabs(static_cast<long double>(b[i])));
  }
  for (const double v : x) {
    xn = std::max(xn, std::fabs(static_cast<long double>(v)));
  }
  return rn == 0.0L ? 0.0L : rn / ((an * xn) + bn);
}

// The bound a returned solution of a square system meets in exact
// arithmetic: the accepted computed backward error 8 (n + 1) u plus the
// error of evaluating it in double, gamma_(n+1) <= 1.01 (n + 1) u, and a
// margin for the norms: 10 (n + 1) u.
inline long double BackwardErrorBound(std::size_t n) {
  return 10.0L * static_cast<long double>(n + 1) *
         static_cast<long double>(std::numeric_limits<double>::epsilon() / 2);
}

// The growth matrix of order n (Wilkinson): unit diagonal, -1 below it,
// 1 in the last column; with partial pivoting the diagonal is pivotal and
// the last column of U grows to 2^(n-1).
inline Rows GrowthMatrix(index_t n) {
  Rows a(At(n), std::vector<double>(At(n), 0.0));
  for (index_t i = 0; i < n; ++i) {
    for (index_t j = 0; j < i; ++j) {
      a[At(i)][At(j)] = -1.0;
    }
    a[At(i)][At(i)] = 1.0;
    a[At(i)][At(n - 1)] = 1.0;
  }
  return a;
}

}  // namespace imce::direct_test

#endif  // IMCE_KERNELS_ALGEBRA_DIRECT_TESTS_DIRECT_TEST_SUPPORT_H_
