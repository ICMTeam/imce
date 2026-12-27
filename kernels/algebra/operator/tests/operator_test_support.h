// SPDX-License-Identifier: Apache-2.0
// The test support of the operator interface (CTX-K-LINOP): the spaces a
// call can run in in this build, exact integer matrices and their reference
// products, arrays in each space made from them (dense by columns, band
// storage, CSR), and a check of any operator against its exact matrix.
//
// The data are small integers, so every partial result of every operator
// is an integer of magnitude far below 2^24 and is computed exactly in
// float and double by any order of the operations (fused or not): the
// expected values are the exact values, evaluated in 64-bit integers.
//
// A CUDA build of the tests (IMCE_OPERATOR_REQUIRE_DEVICE, compiled by
// nvcc) requires the device. Any other build must refuse the device with
// kUnavailable.
#ifndef IMCE_KERNELS_ALGEBRA_OPERATOR_TESTS_OPERATOR_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_OPERATOR_TESTS_OPERATOR_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce::internal_operator_test {

#ifdef IMCE_OPERATOR_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

// The scalar types of the interface.
using ScalarTypes = ::testing::Types<float, double>;

// Every space that must work in this build.
inline std::vector<MemorySpace> Spaces() {
  std::vector<MemorySpace> spaces{MemorySpace::kHost};
  if (kDeviceBuild) {
    spaces.push_back(MemorySpace::kDevice);
  }
  return spaces;
}

inline std::string SpaceName(MemorySpace space) {
  return space == MemorySpace::kHost ? "host" : "device";
}

// ------------------------------------------------------- generator

// A small linear congruential generator (Knuth's MMIX constants), the same
// sequence with every compiler and standard library.
class Generator {
 public:
  explicit Generator(std::uint64_t seed) : state_(seed) {}
  std::uint64_t Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    return state_ >> 11;
  }
  // An integer in [low, high].
  std::int64_t Int(std::int64_t low, std::int64_t high) {
    const auto span = static_cast<std::uint64_t>(high - low + 1);
    return low + static_cast<std::int64_t>(Next() % span);
  }

 private:
  std::uint64_t state_;
};

// ------------------------------------------------- exact matrices

// A dense m x n integer matrix, element (i, j) at i * cols + j.
struct Exact {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<std::int64_t> data;

  Exact(index_t m, index_t n)
      : rows(m), cols(n), data(static_cast<std::size_t>(m * n), 0) {}
  std::int64_t& operator()(index_t i, index_t j) {
    return data[static_cast<std::size_t>((i * cols) + j)];
  }
  std::int64_t operator()(index_t i, index_t j) const {
    return data[static_cast<std::size_t>((i * cols) + j)];
  }
};

// A random matrix with elements in [-4, 4]; each element is zero with
// probability `zero_percent` / 100.
inline Exact RandomExact(index_t m, index_t n, Generator& g,
                         int zero_percent = 0) {
  Exact a(m, n);
  for (std::int64_t& v : a.data) {
    v = g.Int(0, 99) < zero_percent ? 0 : g.Int(-4, 4);
  }
  return a;
}

inline Exact Multiply(const Exact& a, const Exact& b) {
  Exact c(a.rows, b.cols);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < b.cols; ++j) {
      for (index_t k = 0; k < a.cols; ++k) {
        c(i, j) += a(i, k) * b(k, j);
      }
    }
  }
  return c;
}

inline Exact Transposed(const Exact& a) {
  Exact t(a.cols, a.rows);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < a.cols; ++j) {
      t(j, i) = a(i, j);
    }
  }
  return t;
}

// a A + b B.
inline Exact Combine(std::int64_t a, const Exact& x, std::int64_t b,
                     const Exact& y) {
  Exact c(x.rows, x.cols);
  for (std::size_t k = 0; k < c.data.size(); ++k) {
    c.data[k] = (a * x.data[k]) + (b * y.data[k]);
  }
  return c;
}

// A + sigma I (square A).
inline Exact Shifted(const Exact& a, std::int64_t sigma) {
  Exact c = a;
  for (index_t i = 0; i < a.rows; ++i) {
    c(i, i) += sigma;
  }
  return c;
}

// The band part of `a`: zero outside kl sub- and ku superdiagonals.
inline Exact BandPart(const Exact& a, index_t kl, index_t ku) {
  Exact c(a.rows, a.cols);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < a.cols; ++j) {
      if (j - i <= ku && i - j <= kl) {
        c(i, j) = a(i, j);
      }
    }
  }
  return c;
}

// alpha op(A) x + beta y in integers.
inline std::vector<std::int64_t> ExactApply(
    const Exact& a, bool transpose, std::int64_t alpha,
    const std::vector<std::int64_t>& x, std::int64_t beta,
    const std::vector<std::int64_t>& y) {
  const Exact op = transpose ? Transposed(a) : a;
  std::vector<std::int64_t> out(static_cast<std::size_t>(op.rows));
  for (index_t i = 0; i < op.rows; ++i) {
    std::int64_t sum = 0;
    for (index_t j = 0; j < op.cols; ++j) {
      sum += op(i, j) * x[static_cast<std::size_t>(j)];
    }
    out[static_cast<std::size_t>(i)] =
        (alpha * sum) + (beta * y[static_cast<std::size_t>(i)]);
  }
  return out;
}

inline std::vector<std::int64_t> ExactDiagonal(const Exact& a) {
  const index_t n = a.rows < a.cols ? a.rows : a.cols;
  std::vector<std::int64_t> d(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    d[static_cast<std::size_t>(i)] = a(i, i);
  }
  return d;
}

inline std::vector<std::int64_t> RandomVector(index_t n, Generator& g) {
  std::vector<std::int64_t> v(static_cast<std::size_t>(n));
  for (std::int64_t& e : v) {
    e = g.Int(-4, 4);
  }
  return v;
}

// ------------------------------------------------------------- arrays

template <class T>
Array<T, 1> Vector(const std::vector<T>& values, MemorySpace space) {
  Result<Array<T, 1>> host = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(host.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    host->view()(static_cast<index_t>(i)) = values[i];
  }
  if (space == MemorySpace::kHost) {
    return std::move(host).value();
  }
  Result<Array<T, 1>> placed = CreateArray<T, 1>(space, host->extents());
  EXPECT_TRUE(placed.ok()) << placed.status().message();
  EXPECT_TRUE(Copy(*host, *placed).ok());
  return std::move(placed).value();
}

template <class T>
Array<T, 1> VectorOf(const std::vector<std::int64_t>& values,
                     MemorySpace space) {
  std::vector<T> converted(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    converted[i] = static_cast<T>(values[i]);
  }
  return Vector<T>(converted, space);
}

// The elements of a rank-1 array in any space.
template <class T>
std::vector<T> Fetch(const Array<T, 1>& array) {
  Result<Array<T, 1>> host =
      CreateArray<T, 1>(MemorySpace::kHost, array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(array, *host).ok());
  std::vector<T> out(static_cast<std::size_t>(array.extents().extent(0)));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = host->view()(static_cast<index_t>(i));
  }
  return out;
}

// A rank-2 array (left layout, by columns) in `space` from host values
// given by `at(i, j)`.
template <class T, class At>
Array<T, 2> Matrix(index_t m, index_t n, MemorySpace space, At at) {
  Result<Array<T, 2>> host =
      CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(m, n));
  EXPECT_TRUE(host.ok());
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      host->view()(i, j) = at(i, j);
    }
  }
  if (space == MemorySpace::kHost) {
    return std::move(host).value();
  }
  Result<Array<T, 2>> placed = CreateArray<T, 2>(space, host->extents());
  EXPECT_TRUE(placed.ok()) << placed.status().message();
  EXPECT_TRUE(Copy(*host, *placed).ok());
  return std::move(placed).value();
}

template <class T>
Array<T, 2> DenseArray(const Exact& a, MemorySpace space) {
  return Matrix<T>(a.rows, a.cols, space, [&](index_t i, index_t j) {
    return static_cast<T>(a(i, j));
  });
}

// The band storage of the band part of `a` with `extra` rows beyond
// kl + ku + 1; positions outside the matrix and the extra rows hold NaN,
// which the operator must not read.
template <class T>
Array<T, 2> BandArray(const Exact& a, index_t kl, index_t ku, index_t extra,
                      MemorySpace space) {
  return Matrix<T>(kl + ku + 1 + extra, a.cols, space,
                   [&](index_t r, index_t j) {
                     const index_t i = r - ku + j;
                     if (r > kl + ku || i < 0 || i >= a.rows) {
                       return std::numeric_limits<T>::quiet_NaN();
                     }
                     return static_cast<T>(a(i, j));
                   });
}

// The CSR matrix of `a` in `space`, storing its nonzero elements and, when
// `explicit_zeros`, also every zero element of an even column.
template <class T>
CsrMatrix<T> CsrOf(const Exact& a, bool explicit_zeros, MemorySpace space) {
  std::vector<index_t> offsets{0};
  std::vector<index_t> indices;
  std::vector<T> values;
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < a.cols; ++j) {
      if (a(i, j) != 0 || (explicit_zeros && j % 2 == 0)) {
        indices.push_back(j);
        values.push_back(static_cast<T>(a(i, j)));
      }
    }
    offsets.push_back(static_cast<index_t>(indices.size()));
  }
  Array<index_t, 1> o = Vector<index_t>(offsets, MemorySpace::kHost);
  Array<index_t, 1> c = Vector<index_t>(indices, MemorySpace::kHost);
  Array<T, 1> v = Vector<T>(values, MemorySpace::kHost);
  Result<CsrMatrix<T>> made = MakeCsr<T>(a.rows, a.cols, o, c, v);
  EXPECT_TRUE(made.ok()) << made.status().message();
  if (space == MemorySpace::kHost) {
    return std::move(made).value();
  }
  Result<CsrMatrix<T>> placed = ToSpace(*made, space);
  EXPECT_TRUE(placed.ok()) << placed.status().message();
  return std::move(placed).value();
}

// d <- source in `space`, complete when it returns (a test diagonal
// function).
template <class T>
Status CopyInto(MemorySpace space, ReadOnlyArrayView<T, 1> source,
                ArrayView<T, 1> d) {
  Status launched =
      ParallelFor(space, d.extent(0), {d.elements()},
                  [=] IMCE_HOST_DEVICE(index_t i) { d(i) = source(i); })
          .status();
  Status fenced = Fence(space);
  return launched.ok() ? fenced : launched;
}

// ------------------------------------------------------- the check

// Whether `got` is exactly `expected`.
template <class T>
::testing::AssertionResult SameValues(
    const std::vector<T>& got, const std::vector<std::int64_t>& expected) {
  if (got.size() != expected.size()) {
    return ::testing::AssertionFailure()
           << "size " << got.size() << " != " << expected.size();
  }
  for (std::size_t i = 0; i < got.size(); ++i) {
    if (got[i] != static_cast<T>(expected[i])) {
      return ::testing::AssertionFailure()
             << "element " << i << ": " << got[i] << " != " << expected[i];
    }
  }
  return ::testing::AssertionSuccess();
}

// The (alpha, beta) pairs of the check: the general case, beta = 0 (y not
// read), beta = 1, alpha = 0 with beta = 2, 1 and 0.
inline const std::vector<std::pair<std::int64_t, std::int64_t>>& Pairs() {
  static const std::vector<std::pair<std::int64_t, std::int64_t>> pairs{
      {1, 0}, {-2, 3}, {3, 1}, {1, -1}, {0, 2}, {0, 1}, {0, 0}};
  return pairs;
}

// Checks Apply() of `op` for every Transpose and (alpha, beta) pair against
// the exact matrix `a`, on random x and y, and Diagonal() against the
// diagonal of `a`. With beta = 0 the incoming y is NaN (it must not be
// read); with alpha = 0 x is NaN (it must not be read).
template <class T>
void CheckOperator(const LinearOperator<T>& op, const Exact& a,
                   MemorySpace space, Generator& g, const std::string& what) {
  SCOPED_TRACE(what + " in " + SpaceName(space));
  ASSERT_EQ(op.rows(), a.rows);
  ASSERT_EQ(op.cols(), a.cols);
  ASSERT_EQ(op.space(), space);
  const T nan = std::numeric_limits<T>::quiet_NaN();
  for (const Transpose trans : {Transpose::kNo, Transpose::kTranspose,
                                Transpose::kConjugateTranspose}) {
    const bool transpose = trans != Transpose::kNo;
    const index_t n_in = transpose ? a.rows : a.cols;
    const index_t n_out = transpose ? a.cols : a.rows;
    for (const auto& [alpha, beta] : Pairs()) {
      SCOPED_TRACE("op " + std::to_string(static_cast<int>(trans)) +
                   ", alpha " + std::to_string(alpha) + ", beta " +
                   std::to_string(beta));
      const std::vector<std::int64_t> x = RandomVector(n_in, g);
      const std::vector<std::int64_t> y0 = RandomVector(n_out, g);
      Array<T, 1> xa = VectorOf<T>(x, space);
      if (alpha == 0) {
        xa = Vector<T>(std::vector<T>(x.size(), nan), space);
      }
      Array<T, 1> ya = VectorOf<T>(y0, space);
      if (beta == 0) {
        ya = Vector<T>(std::vector<T>(y0.size(), nan), space);
      }
      const Status status = op.Apply(trans, static_cast<T>(alpha), xa.view(),
                                     static_cast<T>(beta), ya.view());
      ASSERT_TRUE(status.ok()) << status.message();
      std::vector<std::int64_t> expected =
          ExactApply(a, transpose, alpha, x, beta, y0);
      if (alpha == 0 && beta == 0) {
        expected.assign(expected.size(), 0);
      }
      EXPECT_TRUE(SameValues(Fetch(ya), expected));
    }
  }
  const index_t n = a.rows < a.cols ? a.rows : a.cols;
  Array<T, 1> d =
      Vector<T>(std::vector<T>(static_cast<std::size_t>(n), nan), space);
  const Status status = op.Diagonal(d.view());
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_TRUE(SameValues(Fetch(d), ExactDiagonal(a)));
}

// The extents of the matrices the tests run over: empty, rectangular both
// ways, square.
inline const std::vector<std::pair<index_t, index_t>>& Shapes() {
  static const std::vector<std::pair<index_t, index_t>> shapes{
      {0, 0}, {0, 3}, {3, 0}, {1, 1}, {4, 4}, {5, 3}, {3, 6}, {7, 7}};
  return shapes;
}

}  // namespace imce::internal_operator_test

#endif  // IMCE_KERNELS_ALGEBRA_OPERATOR_TESTS_OPERATOR_TEST_SUPPORT_H_
