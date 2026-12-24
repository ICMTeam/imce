// SPDX-License-Identifier: Apache-2.0
// Agreement of the cuSPARSE provider with the IMCE device implementation
// (CTX-F-FACTOR A3): on pseudo-random data that do round (values in
// [-1, 1], complex parts independent), CusparseMv, CusparseMm and
// CusparseTriangularSolve satisfy the bound of sparse_blas.h, as the IMCE
// kernels (SparseMv, SparseMm, SparseTriangularSolve) on the device do, and
// the two agree within twice the product bound, or, for the triangular
// solve, within |T^{-1}| times the sum of the two residual bounds. The
// exact products, the moduli, the residuals and |T^{-1}| are evaluated in
// long double from the rounded inputs, independently of the code under
// test. The tests run in a CUDA build with the provider; in any other build
// each test checks that the three routines refuse with kUnavailable
// (device operands in a CUDA build without cuSPARSE, host operands in a CPU
// build).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

#include "cusparse_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_cusparse.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_cusparse_test {
namespace {

template <class T>
class CusparseParityTest : public ::testing::Test {};
TYPED_TEST_SUITE(CusparseParityTest, internal_sparse_test::ScalarTypes);

// The worst ratio of an error to its bound, printed so that the recorded
// output shows how close the results come to the bound.
struct Worst {
  long double ratio = 0;
  void See(long double error, long double bound) {
    if (bound > 0) {
      ratio = std::max(ratio, error / bound);
    } else if (error > 0) {
      ratio = std::numeric_limits<long double>::infinity();
    }
  }
};

// The exact value of row r of alpha A x + beta y and its bound
// gamma_{k_r + 6} (|alpha| sum |a_rj| |x_j| + |beta| |y_r|).
template <class T>
void MvBound(T alpha, const Sparse<T>& a, const std::vector<T>& x, T beta,
             const std::vector<T>& y0, index_t r, Wide* exact,
             long double* bound) {
  Wide s;
  long double magnitude = 0;
  const index_t begin = a.offsets[static_cast<std::size_t>(r)];
  const index_t end = a.offsets[static_cast<std::size_t>(r + 1)];
  for (index_t k = begin; k < end; ++k) {
    const Wide av = WideOf(a.values[static_cast<std::size_t>(k)]);
    const Wide xv = WideOf(
        x[static_cast<std::size_t>(a.indices[static_cast<std::size_t>(k)])]);
    s = s + (av * xv);
    magnitude += Abs(av) * Abs(xv);
  }
  const Wide yv = WideOf(y0[static_cast<std::size_t>(r)]);
  *exact = (WideOf(alpha) * s) + (WideOf(beta) * yv);
  *bound = Gamma<T>(end - begin + 6) *
           ((Abs(WideOf(alpha)) * magnitude) + (Abs(WideOf(beta)) * Abs(yv)));
}

template <class T>
std::vector<std::pair<T, T>> ParityScalars() {
  using R = Real<T>;
  if constexpr (kComplex<T>) {
    return {{T(R{1}), T(R{0})},
            {T(R{0.7}, R{-0.3}), T(R{-1.3}, R{0.4})},
            {T(R{-2.5}), T(R{1})}};
  } else {
    return {{T(1), T(0)}, {T(0.7), T(-1.3)}, {T(-2.5), T(1)}};
  }
}

// Checks row r of both results against the bound and against each other.
template <class T>
void CheckRow(T imce, T provider, Wide exact, long double bound, Worst* worst,
              Worst* agreement) {
  const long double imce_error = Abs(WideOf(imce) - exact);
  const long double provider_error = Abs(WideOf(provider) - exact);
  EXPECT_LE(imce_error, bound);
  EXPECT_LE(provider_error, bound);
  worst->See(provider_error, bound);
  const long double difference = Abs(WideOf(provider) - WideOf(imce));
  EXPECT_LE(difference, 2 * bound);
  agreement->See(difference, 2 * bound);
}

// Where the provider does not run, every routine refuses: device operands
// with kUnavailable (CUDA build without cuSPARSE), host operands with
// kUnavailable without the provider (the CPU builds).
template <class T>
void ExpectRefusedWithoutProvider() {
  const MemorySpace space =
      kDeviceBuild ? MemorySpace::kDevice : MemorySpace::kHost;
  const Sparse<T> t{2, 2, {0, 1, 3}, {0, 0, 1}, {T(1), T(1), T(1)}};
  const CsrMatrix<T> matrix = t.Make(space);
  Array<T, 1> x = Placed(HostArray(std::vector<T>(2, T(1))), space);
  Array<T, 1> y = Placed(HostArray(std::vector<T>(2, T(1))), space);
  Array<T, 2> b = Placed(HostMatrix<T>({{T(1), T(1)}}, 2, false), space);
  Array<T, 2> c = Placed(HostMatrix<T>({{T(1), T(1)}}, 2, false), space);
  EXPECT_EQ(CusparseMv(T(1), matrix, x.view(), T(0), y.view()).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(CusparseMm(T(1), matrix, b.view(), T(0), c.view()).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(
      CusparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kNonUnit,
                              T(1), matrix, x.view(), y.view())
          .code(),
      ErrorCode::kUnavailable);
}

TYPED_TEST(CusparseParityTest, MvAgreesWithinTheStatedBound) {
  using T = TypeParam;
  if (!kProviderRuns) {
    ExpectRefusedWithoutProvider<T>();
    return;
  }
  Generator g(41);
  Worst worst;
  Worst agreement;
  for (const auto& [m, n, density] :
       std::vector<std::tuple<index_t, index_t, double>>{
           {300, 200, 0.05}, {64, 64, 0.5}, {17, 900, 0.2}, {1, 1, 1.0}}) {
    const Sparse<T> a = RandomSparse<T>(g, m, n, density);
    for (const auto& [alpha, beta] : ParityScalars<T>()) {
      const std::vector<T> x = RandomValues<T>(g, n);
      const std::vector<T> y0 = RandomValues<T>(g, m);
      const std::vector<T> imce = RunMv(Which::kImce, alpha, a, x, beta, y0);
      const std::vector<T> provider =
          RunMv(Which::kCusparse, alpha, a, x, beta, y0);
      for (index_t r = 0; r < m; ++r) {
        Wide exact;
        long double bound = 0;
        MvBound(alpha, a, x, beta, y0, r, &exact, &bound);
        SCOPED_TRACE(::testing::Message() << m << "x" << n << " row " << r);
        CheckRow(imce[static_cast<std::size_t>(r)],
                 provider[static_cast<std::size_t>(r)], exact, bound, &worst,
                 &agreement);
      }
    }
  }
  std::cout << "CusparseMv: worst error / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |cuSPARSE - IMCE| / (2 bound) "
            << static_cast<double>(agreement.ratio) << "\n";
}

TYPED_TEST(CusparseParityTest, MmAgreesWithinTheStatedBound) {
  using T = TypeParam;
  if (!kProviderRuns) {
    ExpectRefusedWithoutProvider<T>();
    return;
  }
  Generator g(42);
  Worst worst;
  Worst agreement;
  const index_t m = 120;
  const index_t n = 90;
  const index_t p = 7;
  const Sparse<T> a = RandomSparse<T>(g, m, n, 0.1);
  for (const bool right : {false, true}) {
    for (const auto& [alpha, beta] : ParityScalars<T>()) {
      std::vector<std::vector<T>> b;
      std::vector<std::vector<T>> c0;
      for (index_t j = 0; j < p; ++j) {
        b.push_back(RandomValues<T>(g, n));
        c0.push_back(RandomValues<T>(g, m));
      }
      const std::vector<T> imce =
          RunMm(Which::kImce, alpha, a, b, beta, c0, right);
      const std::vector<T> provider =
          RunMm(Which::kCusparse, alpha, a, b, beta, c0, right);
      for (index_t j = 0; j < p; ++j) {
        for (index_t r = 0; r < m; ++r) {
          Wide exact;
          long double bound = 0;
          MvBound(alpha, a, b[static_cast<std::size_t>(j)], beta,
                  c0[static_cast<std::size_t>(j)], r, &exact, &bound);
          const auto at = static_cast<std::size_t>((j * m) + r);
          SCOPED_TRACE(::testing::Message() << (right ? "right" : "left")
                                            << " row " << r << " column " << j);
          CheckRow(imce[at], provider[at], exact, bound, &worst, &agreement);
        }
      }
    }
  }
  std::cout << "CusparseMm: worst error / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |cuSPARSE - IMCE| / (2 bound) "
            << static_cast<double>(agreement.ratio) << "\n";
}

// The dense triangle T (ones on the diagonal when `unit`) in long double,
// element (i, j) at i * n + j: entries of the other triangle, and a stored
// diagonal under a unit diagonal, are left out.
template <class T>
std::vector<Wide> DenseTriangle(const Sparse<T>& t, bool lower, bool unit) {
  const index_t n = t.rows;
  std::vector<Wide> dense(static_cast<std::size_t>(n * n));
  for (index_t i = 0; i < n; ++i) {
    for (index_t k = t.offsets[static_cast<std::size_t>(i)];
         k < t.offsets[static_cast<std::size_t>(i + 1)]; ++k) {
      const index_t j = t.indices[static_cast<std::size_t>(k)];
      if ((lower ? j < i : j > i) || (j == i && !unit)) {
        dense[static_cast<std::size_t>((i * n) + j)] =
            WideOf(t.values[static_cast<std::size_t>(k)]);
      }
    }
    if (unit) {
      dense[static_cast<std::size_t>((i * n) + i)] = {1, 0};
    }
  }
  return dense;
}

// |T^{-1}| in long double, by substitution for each column of the
// identity, element (i, j) at i * n + j.
std::vector<long double> AbsInverse(const std::vector<Wide>& dense, index_t n,
                                    bool lower) {
  std::vector<long double> out(static_cast<std::size_t>(n * n));
  std::vector<Wide> x(static_cast<std::size_t>(n));
  for (index_t c = 0; c < n; ++c) {
    for (index_t step = 0; step < n; ++step) {
      const index_t i = lower ? step : n - 1 - step;
      Wide s = i == c ? Wide{1, 0} : Wide{};
      for (index_t j = 0; j < n; ++j) {
        if (lower ? j < i : j > i) {
          s = s - (dense[static_cast<std::size_t>((i * n) + j)] *
                   x[static_cast<std::size_t>(j)]);
        }
      }
      x[static_cast<std::size_t>(i)] =
          s / dense[static_cast<std::size_t>((i * n) + i)];
    }
    for (index_t i = 0; i < n; ++i) {
      out[static_cast<std::size_t>((i * n) + c)] =
          Abs(x[static_cast<std::size_t>(i)]);
    }
  }
  return out;
}

// The residual bound gamma_{k_r + 10} (|alpha| |b_r| + sum |t_rj| |x_j|) of
// each row of a solution x, checking the residual against it.
template <class T>
std::vector<long double> ResidualBounds(const std::vector<Wide>& dense,
                                        index_t n, bool unit, T alpha,
                                        const std::vector<T>& b,
                                        const std::vector<T>& x, Worst* worst) {
  std::vector<long double> bounds;
  for (index_t i = 0; i < n; ++i) {
    const Wide bi = WideOf(b[static_cast<std::size_t>(i)]);
    Wide r = WideOf(alpha) * bi;
    long double magnitude = Abs(WideOf(alpha)) * Abs(bi);
    index_t used = 0;
    for (index_t j = 0; j < n; ++j) {
      const Wide tij = dense[static_cast<std::size_t>((i * n) + j)];
      if (tij.re != 0 || tij.im != 0) {
        const Wide xj = WideOf(x[static_cast<std::size_t>(j)]);
        r = r - (tij * xj);
        magnitude += Abs(tij) * Abs(xj);
        used += (j != i || !unit) ? 1 : 0;
      }
    }
    const long double bound = Gamma<T>(used + 10) * magnitude;
    EXPECT_LE(Abs(r), bound) << "row " << i;
    if (worst != nullptr) {
      worst->See(Abs(r), bound);
    }
    bounds.push_back(bound);
  }
  return bounds;
}

TYPED_TEST(CusparseParityTest, TriangularSolveAgreesWithinTheStatedBound) {
  using T = TypeParam;
  using R = Real<T>;
  if (!kProviderRuns) {
    ExpectRefusedWithoutProvider<T>();
    return;
  }
  Generator g(43);
  Worst worst;
  Worst agreement;
  const index_t n = 150;
  T alpha{};
  if constexpr (kComplex<T>) {
    alpha = T(R{0.6}, R{-0.45});
  } else {
    alpha = T(R{-0.75});
  }
  for (const bool lower : {true, false}) {
    for (const bool unit : {false, true}) {
      SCOPED_TRACE(::testing::Message()
                   << (lower ? "lower" : "upper") << (unit ? " unit" : ""));
      const Sparse<T> t = RandomTriangle<T>(g, n, lower, unit);
      const std::vector<T> b = RandomValues<T>(g, n);
      const std::vector<Wide> dense = DenseTriangle(t, lower, unit);
      const std::vector<T> imce =
          RunSolve(Which::kImce, lower, unit, alpha, t, b);
      const std::vector<T> provider =
          RunSolve(Which::kCusparse, lower, unit, alpha, t, b);
      const std::vector<long double> imce_bounds =
          ResidualBounds(dense, n, unit, alpha, b, imce, nullptr);
      const std::vector<long double> provider_bounds =
          ResidualBounds(dense, n, unit, alpha, b, provider, &worst);
      // x_cuSPARSE - x_IMCE = T^{-1} (r_IMCE - r_cuSPARSE).
      const std::vector<long double> inverse = AbsInverse(dense, n, lower);
      for (index_t i = 0; i < n; ++i) {
        long double allowed = 0;
        for (index_t j = 0; j < n; ++j) {
          allowed += inverse[static_cast<std::size_t>((i * n) + j)] *
                     (imce_bounds[static_cast<std::size_t>(j)] +
                      provider_bounds[static_cast<std::size_t>(j)]);
        }
        const long double difference =
            Abs(WideOf(provider[static_cast<std::size_t>(i)]) -
                WideOf(imce[static_cast<std::size_t>(i)]));
        EXPECT_LE(difference, allowed) << "row " << i;
        agreement.See(difference, allowed);
      }
    }
  }
  std::cout << "CusparseTriangularSolve: worst residual / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |cuSPARSE - IMCE| / allowed "
            << static_cast<double>(agreement.ratio) << "\n";
}

}  // namespace
}  // namespace imce::internal_cusparse_test
