// SPDX-License-Identifier: Apache-2.0
// The test support of foundation/linalg/factor (CTX-F-FACTOR): host
// matrices and vectors with a padded leading dimension or a stride, copies
// to and from the device, the reference arithmetic in long double
// (products, norms, orthogonal matrices from Householder reflections with
// pseudo-random vectors, matrices with chosen singular values), and the
// paths a call can take in this build.
//
// A build with IMCE_FACTOR_REQUIRE_DEVICE (the CUDA build) requires the
// device; IMCE_FACTOR_REQUIRE_LAPACK and IMCE_FACTOR_REQUIRE_CUSOLVER
// require the providers to be built in. Nothing here calls the module's
// factorisations: expected values come from the constructions below.
#ifndef IMCE_FOUNDATION_LINALG_FACTOR_TESTS_FACTOR_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_LINALG_FACTOR_TESTS_FACTOR_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_factor_test {

#ifdef IMCE_FACTOR_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif
#ifdef IMCE_FACTOR_REQUIRE_LAPACK
inline constexpr bool kLapackBuild = true;
#else
inline constexpr bool kLapackBuild = false;
#endif
#ifdef IMCE_FACTOR_REQUIRE_CUSOLVER
inline constexpr bool kCusolverBuild = true;
#else
inline constexpr bool kCusolverBuild = false;
#endif

using LD = long double;

// The unit roundoff of T, in long double.
template <class T>
constexpr LD kU = static_cast<LD>(std::numeric_limits<T>::epsilon()) / 2;

// ------------------------------------------------------ reference matrices

// A dense matrix stored by columns in long double.
struct Ref {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<LD> v;

  Ref() = default;
  Ref(index_t r, index_t c)
      : rows(r), cols(c), v(static_cast<std::size_t>(r * c), 0.0L) {}

  LD& operator()(index_t i, index_t j) {
    return v[static_cast<std::size_t>(i + (j * rows))];
  }
  [[nodiscard]] LD operator()(index_t i, index_t j) const {
    return v[static_cast<std::size_t>(i + (j * rows))];
  }
};

inline Ref Identity(index_t n) {
  Ref r(n, n);
  for (index_t i = 0; i < n; ++i) {
    r(i, i) = 1;
  }
  return r;
}

inline Ref Multiply(const Ref& a, const Ref& b) {
  Ref c(a.rows, b.cols);
  for (index_t j = 0; j < b.cols; ++j) {
    for (index_t k = 0; k < a.cols; ++k) {
      const LD bkj = b(k, j);
      for (index_t i = 0; i < a.rows; ++i) {
        c(i, j) += a(i, k) * bkj;
      }
    }
  }
  return c;
}

inline Ref Transpose(const Ref& a) {
  Ref t(a.cols, a.rows);
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      t(j, i) = a(i, j);
    }
  }
  return t;
}

inline Ref Subtract(const Ref& a, const Ref& b) {
  Ref c(a.rows, a.cols);
  for (std::size_t i = 0; i < a.v.size(); ++i) {
    c.v[i] = a.v[i] - b.v[i];
  }
  return c;
}

// The largest magnitude of the elements.
inline LD MaxAbs(const Ref& a) {
  LD m = 0;
  for (const LD x : a.v) {
    m = std::max(m, std::fabs(x));
  }
  return m;
}

// The Frobenius norm.
inline LD Frobenius(const Ref& a) {
  LD s = 0;
  for (const LD x : a.v) {
    s += x * x;
  }
  return std::sqrt(s);
}

// A deterministic stream of values in [-1, 1].
class Draw {
 public:
  explicit Draw(std::uint64_t seed) : state_(seed) {}

  LD Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    return (static_cast<LD>(state_ >> 11U) /
            static_cast<LD>(1ULL << 53U)) * 2.0L -
           1.0L;
  }

 private:
  std::uint64_t state_;
};

// An orthogonal n x n matrix (to long double precision): the product of n
// Householder reflections with pseudo-random vectors.
inline Ref RandomOrthogonal(index_t n, std::uint64_t seed) {
  Draw draw(seed);
  Ref q = Identity(n);
  std::vector<LD> v(static_cast<std::size_t>(n));
  for (index_t r = 0; r < n; ++r) {
    LD norm = 0;
    for (auto& x : v) {
      x = draw.Next();
      norm += x * x;
    }
    if (norm == 0) {
      continue;
    }
    for (index_t j = 0; j < n; ++j) {  // q <- q (I - 2 v v^T / v^T v)
      LD dot = 0;
      for (index_t i = 0; i < n; ++i) {
        dot += q(j, i) * v[static_cast<std::size_t>(i)];
      }
      for (index_t i = 0; i < n; ++i) {
        q(j, i) -= 2 * dot * v[static_cast<std::size_t>(i)] / norm;
      }
    }
  }
  return q;
}

// U diag(sigma) V^T with U (m x m) and V (n x n) from RandomOrthogonal().
inline Ref WithSingularValues(index_t m, index_t n,
                              const std::vector<LD>& sigma,
                              std::uint64_t seed) {
  const Ref u = RandomOrthogonal(m, seed);
  const Ref v = RandomOrthogonal(n, seed + 7);
  Ref d(m, n);
  for (std::size_t k = 0; k < sigma.size(); ++k) {
    d(static_cast<index_t>(k), static_cast<index_t>(k)) = sigma[k];
  }
  return Multiply(Multiply(u, d), Transpose(v));
}

// Q diag(lambda) Q^T (symmetric, eigenvalues lambda).
inline Ref WithEigenvalues(const std::vector<LD>& lambda, std::uint64_t seed) {
  const auto n = static_cast<index_t>(lambda.size());
  const Ref q = RandomOrthogonal(n, seed);
  Ref d(n, n);
  for (index_t k = 0; k < n; ++k) {
    d(k, k) = lambda[static_cast<std::size_t>(k)];
  }
  return Multiply(Multiply(q, d), Transpose(q));
}

// The tridiagonal Toeplitz matrix with `sub`, `diag`, `super`.
inline Ref Tridiagonal(index_t n, LD sub, LD diag, LD super) {
  Ref t(n, n);
  for (index_t i = 0; i < n; ++i) {
    t(i, i) = diag;
    if (i + 1 < n) {
      t(i + 1, i) = sub;
      t(i, i + 1) = super;
    }
  }
  return t;
}

// ------------------------------------------------------- host operands

// A host matrix stored by columns with `pad` unused rows below each
// column (set to `fill`).
template <class T>
class Mat {
 public:
  Mat(index_t rows, index_t cols, index_t pad = 0, T fill = T{0})
      : rows_(rows),
        cols_(cols),
        ld_(std::max<index_t>(rows, 1) + pad),
        data_(static_cast<std::size_t>(std::max<index_t>(ld_ * cols, 1)),
              fill) {}

  // Rounds a reference matrix to T.
  static Mat FromRef(const Ref& r, index_t pad = 0) {
    Mat m(r.rows, r.cols, pad, std::numeric_limits<T>::quiet_NaN());
    for (index_t j = 0; j < r.cols; ++j) {
      for (index_t i = 0; i < r.rows; ++i) {
        m(i, j) = static_cast<T>(r(i, j));
      }
    }
    return m;
  }

  T& operator()(index_t i, index_t j) {
    return data_[static_cast<std::size_t>(i + (j * ld_))];
  }
  T operator()(index_t i, index_t j) const {
    return data_[static_cast<std::size_t>(i + (j * ld_))];
  }

  [[nodiscard]] Ref ToRef() const {
    Ref r(rows_, cols_);
    for (index_t j = 0; j < cols_; ++j) {
      for (index_t i = 0; i < rows_; ++i) {
        r(i, j) = static_cast<LD>((*this)(i, j));
      }
    }
    return r;
  }

  // The view of the matrix, labelled with `space` (host memory: for the
  // refusals that come before any access).
  ArrayView<T, 2> View(MemorySpace space = MemorySpace::kHost) {
    Result<Extents<2>> extents = MakeExtents(rows_, cols_);
    Result<Layout<2>> layout =
        MakeLayout(*extents, LayoutStride<2>{{1, ld_}});
    Result<ArrayView<T, 2>> view = MakeArrayView(
        imce::View<T>(data_.data(), static_cast<index_t>(data_.size()),
                      space),
        *layout);
    EXPECT_TRUE(view.ok()) << view.status().message();
    return *view;
  }

  // A view in the right layout (stored by rows), which is refused.
  ArrayView<T, 2> RowMajorView() {
    Result<Extents<2>> extents = MakeExtents(rows_, cols_);
    Result<Layout<2>> layout = MakeLayout(*extents, LayoutRight{});
    Result<ArrayView<T, 2>> view = MakeArrayView(
        imce::View<T>(data_.data(), static_cast<index_t>(data_.size()),
                      MemorySpace::kHost),
        *layout);
    EXPECT_TRUE(view.ok());
    return *view;
  }

  [[nodiscard]] index_t rows() const { return rows_; }
  [[nodiscard]] index_t cols() const { return cols_; }
  [[nodiscard]] index_t ld() const { return ld_; }
  std::vector<T>& data() { return data_; }
  [[nodiscard]] const std::vector<T>& data() const { return data_; }

 private:
  index_t rows_;
  index_t cols_;
  index_t ld_;
  std::vector<T> data_;
};

// A host vector of n elements with stride `inc` (the elements between set
// to `fill`).
template <class T>
class Vec {
 public:
  explicit Vec(index_t n, index_t inc = 1, T fill = T{})
      : n_(n),
        inc_(inc),
        data_(static_cast<std::size_t>(std::max<index_t>(((n - 1) * inc) + 1,
                                                         1)),
              fill) {}

  T& operator[](index_t i) { return data_[static_cast<std::size_t>(i * inc_)]; }
  T operator[](index_t i) const {
    return data_[static_cast<std::size_t>(i * inc_)];
  }

  ArrayView<T, 1> View(MemorySpace space = MemorySpace::kHost) {
    Result<Extents<1>> extents = MakeExtents(n_);
    Result<Layout<1>> layout = MakeLayout(*extents, LayoutStride<1>{{inc_}});
    Result<ArrayView<T, 1>> view = MakeArrayView(
        imce::View<T>(data_.data(), static_cast<index_t>(data_.size()),
                      space),
        *layout);
    EXPECT_TRUE(view.ok()) << view.status().message();
    return *view;
  }

  [[nodiscard]] index_t size() const { return n_; }
  std::vector<T>& data() { return data_; }

 private:
  index_t n_;
  index_t inc_;
  std::vector<T> data_;
};

// ------------------------------------------------------ device operands

// A device copy of host storage, with a view of the same layout.
template <class T>
class OnDevice {
 public:
  explicit OnDevice(const std::vector<T>& host) {
    Result<Buffer<T>> device = CreateBuffer<T>(
        MemorySpace::kDevice, static_cast<index_t>(host.size()));
    EXPECT_TRUE(device.ok()) << device.status().message();
    device_ = std::move(*device);
    Put(host);
  }

  void Put(const std::vector<T>& host) {
    Result<Buffer<T>> staging = CreateBuffer<T>(
        MemorySpace::kHost, static_cast<index_t>(host.size()));
    ASSERT_TRUE(staging.ok());
    std::copy(host.begin(), host.end(), staging->view().data());
    ASSERT_TRUE(Copy(*staging, device_).ok());
  }

  void Get(std::vector<T>& host) const {
    Result<Buffer<T>> staging = CreateBuffer<T>(
        MemorySpace::kHost, static_cast<index_t>(host.size()));
    ASSERT_TRUE(staging.ok());
    ASSERT_TRUE(Copy(device_, *staging).ok());
    std::copy(staging->view().data(),
              staging->view().data() + host.size(), host.begin());
  }

  ArrayView<T, 2> Matrix(index_t rows, index_t cols, index_t ld) const {
    Result<Extents<2>> extents = MakeExtents(rows, cols);
    Result<Layout<2>> layout = MakeLayout(*extents, LayoutStride<2>{{1, ld}});
    Result<ArrayView<T, 2>> view = MakeArrayView(device_.view(), *layout);
    EXPECT_TRUE(view.ok());
    return *view;
  }

  ArrayView<T, 1> Vector(index_t n, index_t inc) const {
    Result<Extents<1>> extents = MakeExtents(n);
    Result<Layout<1>> layout = MakeLayout(*extents, LayoutStride<1>{{inc}});
    Result<ArrayView<T, 1>> view = MakeArrayView(device_.view(), *layout);
    EXPECT_TRUE(view.ok());
    return *view;
  }

 private:
  Buffer<T> device_;
};

// ------------------------------------------------------------- checks

// Expects `got` within `bound` of `want`, with a message.
inline void ExpectNear(LD got, LD want, LD bound, const char* what) {
  EXPECT_LE(std::fabs(got - want), bound)
      << what << ": got " << static_cast<double>(got) << ", want "
      << static_cast<double>(want) << ", bound "
      << static_cast<double>(bound);
}

// ||A X - B||_F / (||A||_F ||X||_F + ||B||_F): the normwise backward
// error of a solution X of A X = B.
inline LD SolveBackwardError(const Ref& a, const Ref& x, const Ref& b) {
  const LD r = Frobenius(Subtract(Multiply(a, x), b));
  const LD scale = (Frobenius(a) * Frobenius(x)) + Frobenius(b);
  return scale == 0 ? r : r / scale;
}

// ||Q^T Q - I||_F for the columns of q.
inline LD OrthogonalityError(const Ref& q) {
  return Frobenius(Subtract(Multiply(Transpose(q), q), Identity(q.cols)));
}

// Selects the host provider; expects it to be built in.
inline void SelectHost(FactorProvider provider) {
  ASSERT_TRUE(SelectFactorProvider(MemorySpace::kHost, provider).ok());
  ASSERT_EQ(SelectedFactorProvider(MemorySpace::kHost), provider);
}

}  // namespace imce::internal_factor_test

#endif  // IMCE_FOUNDATION_LINALG_FACTOR_TESTS_FACTOR_TEST_SUPPORT_H_
