// SPDX-License-Identifier: Apache-2.0
// The test support of the Krylov solvers (CTX-K-KRYLOV): the spaces a call
// can run in in this build, sparse test matrices with exact right-hand
// sides and closed-form bounds of ||A^{-1}||_2, their CSR operators in
// each space, and the checks of a returned solution.
//
// The matrices are tridiagonal with entries that are integers or halves,
// and the exact solutions small integers, so b = A x* is exact in float and
// double. With L = tridiag(-1, 2, -1) of order n, whose eigenvalues are
// 2 - 2 cos(k pi / (n + 1)), k = 1..n:
// - kSpd:          A = L + D, D = diag(i mod 7) >= 0: lambda_min(A) >=
//                  lambda_min(L), so ||A^{-1}||_2 <= 1 / lambda_min(L);
// - kIndefinite:   A = L - (3/2) I, symmetric with eigenvalues
//                  2 - 2 cos(k pi / (n + 1)) - 3/2 of both signs, so
//                  ||A^{-1}||_2 = 1 / min_k |2 - 2 cos(k pi/(n + 1)) - 3/2|;
// - kNonsymmetric: A = L + D + K with K = (1/2) tridiag(-1, 0, 1)
//                  skew-symmetric: x^T A x = x^T (L + D) x >=
//                  lambda_min(L) |x|^2, so ||A x||_2 >= lambda_min(L) |x|_2
//                  and ||A^{-1}||_2 <= 1 / lambda_min(L).
// These bounds are formulas, independent of the code under test.
//
// The checks of a solution (CheckSolution) evaluate in long double
//   R = || b - A x ||_2   and   S = || |A| |x| + |b| ||_2
// and require, with theta = max(tau_a, tau_r ||b||_2) computed by the test
// in long double from the tolerances it passed and its own b (never the
// threshold the solver reports, which CheckThreshold checks separately
// against the same value to (n + 2) 2^-52 relative, the rounding of a sum
// of n squares in double and its square root), u = 2^-53 (double) or
// 2^-24 (float) and k = 3 (the most entries of a row),
//   R <= theta (1 + n 2^-52) + (k + 2) u S      (the residual rounds as
//                                                Apply() and the norm do)
//   ||x - x*||_2 <= bound(A^{-1}) R (1 + 2^-40) (forward error)
// and that every element of x is finite.
//
// A CUDA build of the device test (IMCE_KRYLOV_REQUIRE_DEVICE, compiled by
// nvcc) requires the device. Any other build must refuse the device with
// kUnavailable.
#ifndef IMCE_KERNELS_ALGEBRA_KRYLOV_TESTS_KRYLOV_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_KRYLOV_TESTS_KRYLOV_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::internal_krylov_test {

#ifdef IMCE_KRYLOV_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

using ScalarTypes = ::testing::Types<float, double>;

// Every method, in the order of KrylovMethod.
inline const std::vector<KrylovMethod>& AllMethods() {
  static const std::vector<KrylovMethod> methods{
      KrylovMethod::kPcg,           KrylovMethod::kMinres,
      KrylovMethod::kSymmlq,        KrylovMethod::kGmres,
      KrylovMethod::kFlexibleGmres, KrylovMethod::kBicgstab,
      KrylovMethod::kBicgstabL,     KrylovMethod::kCgs,
      KrylovMethod::kTfqmr};
  return methods;
}

inline bool IsSymmetricMethod(KrylovMethod m) {
  return m == KrylovMethod::kPcg || m == KrylovMethod::kMinres ||
         m == KrylovMethod::kSymmlq;
}

inline std::string MethodName(KrylovMethod m) {
  switch (m) {
    case KrylovMethod::kPcg:
      return "PCG";
    case KrylovMethod::kMinres:
      return "MINRES";
    case KrylovMethod::kSymmlq:
      return "SYMMLQ";
    case KrylovMethod::kGmres:
      return "GMRES";
    case KrylovMethod::kFlexibleGmres:
      return "FGMRES";
    case KrylovMethod::kBicgstab:
      return "BiCGSTAB";
    case KrylovMethod::kBicgstabL:
      return "BiCGSTAB(l)";
    case KrylovMethod::kCgs:
      return "CGS";
    case KrylovMethod::kTfqmr:
      return "TFQMR";
  }
  return "?";
}

// --------------------------------------------------------------- matrices

// A square sparse matrix by rows (column, value), values exact in float.
struct Sparse {
  index_t n = 0;
  std::vector<std::vector<std::pair<index_t, double>>> rows;
};

enum class Kind : std::uint8_t { kSpd, kIndefinite, kNonsymmetric };

inline std::string KindName(Kind k) {
  switch (k) {
    case Kind::kSpd:
      return "spd";
    case Kind::kIndefinite:
      return "indefinite";
    case Kind::kNonsymmetric:
      return "nonsymmetric";
  }
  return "?";
}

inline Sparse Tridiagonal(index_t n, double sub, double super, double shift,
                          bool varying) {
  Sparse a{n, std::vector<std::vector<std::pair<index_t, double>>>(
                  static_cast<std::size_t>(n))};
  for (index_t i = 0; i < n; ++i) {
    auto& row = a.rows[static_cast<std::size_t>(i)];
    if (i > 0) {
      row.emplace_back(i - 1, sub);
    }
    const double d = 2.0 + shift + (varying ? static_cast<double>(i % 7) : 0.0);
    row.emplace_back(i, d);
    if (i + 1 < n) {
      row.emplace_back(i + 1, super);
    }
  }
  return a;
}

inline Sparse Problem(Kind kind, index_t n) {
  switch (kind) {
    case Kind::kSpd:
      return Tridiagonal(n, -1.0, -1.0, 0.0, true);
    case Kind::kIndefinite:
      return Tridiagonal(n, -1.0, -1.0, -1.5, false);
    case Kind::kNonsymmetric:
      // L + D + (1/2) tridiag(-1, 0, 1): sub -1.5, super -0.5.
      return Tridiagonal(n, -1.5, -0.5, 0.0, true);
  }
  return Sparse{};
}

// The closed-form bound of ||A^{-1}||_2 of the file comment.
inline double InverseBound(Kind kind, index_t n) {
  const double h = std::numbers::pi / static_cast<double>(n + 1);
  if (kind == Kind::kIndefinite) {
    double smallest = std::numeric_limits<double>::infinity();
    for (index_t k = 1; k <= n; ++k) {
      const double lambda =
          2.0 - (2.0 * std::cos(static_cast<double>(k) * h)) - 1.5;
      smallest = std::min(smallest, std::fabs(lambda));
    }
    return 1.0 / smallest;
  }
  return 1.0 / (2.0 - (2.0 * std::cos(h)));
}

// x*: small integers in -2..2, none all zero.
inline std::vector<double> Solution(index_t n) {
  std::vector<double> x(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    x[static_cast<std::size_t>(i)] = static_cast<double>(((3 * i) % 5) - 2);
  }
  return x;
}

inline std::vector<long double> MultiplyExact(const Sparse& a,
                                              const std::vector<double>& x) {
  std::vector<long double> y(static_cast<std::size_t>(a.n), 0.0L);
  for (index_t i = 0; i < a.n; ++i) {
    for (const auto& [j, v] : a.rows[static_cast<std::size_t>(i)]) {
      y[static_cast<std::size_t>(i)] +=
          static_cast<long double>(v) *
          static_cast<long double>(x[static_cast<std::size_t>(j)]);
    }
  }
  return y;
}

// b = A x*, exact (integers and halves).
inline std::vector<double> RightHandSide(const Sparse& a,
                                         const std::vector<double>& x) {
  const std::vector<long double> y = MultiplyExact(a, x);
  std::vector<double> b(y.size());
  for (std::size_t i = 0; i < y.size(); ++i) {
    b[i] = static_cast<double>(y[i]);
  }
  return b;
}

// --------------------------------------------------------------- arrays

template <class T>
Array<T, 1> Vector(const std::vector<double>& values, MemorySpace space) {
  Result<Array<T, 1>> host = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(host.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    host->view()(static_cast<index_t>(i)) = static_cast<T>(values[i]);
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
std::vector<double> Fetch(const Array<T, 1>& array) {
  Result<Array<T, 1>> host =
      CreateArray<T, 1>(MemorySpace::kHost, array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(array, *host).ok());
  std::vector<double> out(static_cast<std::size_t>(array.extents().extent(0)));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = static_cast<double>(host->view()(static_cast<index_t>(i)));
  }
  return out;
}

template <class T>
CsrMatrix<T> CsrOf(const Sparse& a, MemorySpace space) {
  std::vector<double> offsets{0.0};
  std::vector<double> indices;
  std::vector<double> values;
  for (const auto& row : a.rows) {
    for (const auto& [j, v] : row) {
      indices.push_back(static_cast<double>(j));
      values.push_back(v);
    }
    offsets.push_back(static_cast<double>(indices.size()));
  }
  Array<index_t, 1> o = Vector<index_t>(offsets, MemorySpace::kHost);
  Array<index_t, 1> c = Vector<index_t>(indices, MemorySpace::kHost);
  Array<T, 1> v = Vector<T>(values, MemorySpace::kHost);
  Result<CsrMatrix<T>> made = MakeCsr<T>(a.n, a.n, o, c, v);
  EXPECT_TRUE(made.ok()) << made.status().message();
  if (space == MemorySpace::kHost) {
    return std::move(made).value();
  }
  Result<CsrMatrix<T>> placed = ToSpace(*made, space);
  EXPECT_TRUE(placed.ok()) << placed.status().message();
  return std::move(placed).value();
}

template <class T>
SparseOperator<T> OperatorOf(const Sparse& a, MemorySpace space) {
  Result<SparseOperator<T>> op = MakeSparseOperator<T>(CsrOf<T>(a, space));
  EXPECT_TRUE(op.ok()) << op.status().message();
  return std::move(op).value();
}

// The diagonal matrix of the given values.
inline Sparse Diagonal(const std::vector<double>& d) {
  Sparse a{static_cast<index_t>(d.size()),
           std::vector<std::vector<std::pair<index_t, double>>>(d.size())};
  for (std::size_t i = 0; i < d.size(); ++i) {
    a.rows[i].emplace_back(static_cast<index_t>(i), d[i]);
  }
  return a;
}

// Jacobi: diag(1 / a_ii).
inline Sparse Jacobi(const Sparse& a) {
  std::vector<double> d(static_cast<std::size_t>(a.n));
  for (index_t i = 0; i < a.n; ++i) {
    for (const auto& [j, v] : a.rows[static_cast<std::size_t>(i)]) {
      if (j == i) {
        d[static_cast<std::size_t>(i)] = 1.0 / v;
      }
    }
  }
  return Diagonal(d);
}

// A second positive diagonal preconditioner: diag(1 / (1 + i mod 3)).
inline Sparse Scaling(index_t n) {
  std::vector<double> d(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    d[static_cast<std::size_t>(i)] = 1.0 / (1.0 + static_cast<double>(i % 3));
  }
  return Diagonal(d);
}

// --------------------------------------------------------------- checks

template <class T>
constexpr double UnitRoundoff() {
  return std::same_as<T, float> ? 0x1p-24 : 0x1p-53;
}

struct Residual {
  long double r = 0.0L;  // ||b - A x||_2
  long double s = 0.0L;  // || |A||x| + |b| ||_2
};

inline Residual ResidualOf(const Sparse& a, const std::vector<double>& b,
                           const std::vector<double>& x) {
  long double rr = 0.0L;
  long double ss = 0.0L;
  for (index_t i = 0; i < a.n; ++i) {
    const auto k = static_cast<std::size_t>(i);
    long double ax = 0.0L;
    long double abs = std::fabs(static_cast<long double>(b[k]));
    for (const auto& [j, v] : a.rows[k]) {
      const long double term =
          static_cast<long double>(v) *
          static_cast<long double>(x[static_cast<std::size_t>(j)]);
      ax += term;
      abs += std::fabs(term);
    }
    const long double ri = static_cast<long double>(b[k]) - ax;
    rr += ri * ri;
    ss += abs * abs;
  }
  return Residual{std::sqrt(rr), std::sqrt(ss)};
}

// theta = max(tau_a, tau_r ||b||_2), in long double.
inline long double Threshold(const std::vector<double>& b, double tau_r,
                             double tau_a) {
  long double bb = 0.0L;
  for (double e : b) {
    bb += static_cast<long double>(e) * static_cast<long double>(e);
  }
  const long double relative = static_cast<long double>(tau_r) * std::sqrt(bb);
  const auto absolute = static_cast<long double>(tau_a);
  return relative > absolute ? relative : absolute;
}

// The reported threshold against theta (see the file comment).
inline ::testing::AssertionResult CheckThreshold(double reported,
                                                 const std::vector<double>& b,
                                                 double tau_r, double tau_a) {
  const long double theta = Threshold(b, tau_r, tau_a);
  const long double slack =
      theta * static_cast<long double>(b.size() + 2) * 0x1p-52L;
  if (!(std::fabs(static_cast<long double>(reported) - theta) <= slack)) {
    return ::testing::AssertionFailure()
           << "threshold " << reported << " != " << static_cast<double>(theta);
  }
  return ::testing::AssertionSuccess();
}

// The checks of the file comment, for a converged solve with the
// tolerances tau_r and tau_a.
template <class T>
::testing::AssertionResult CheckSolution(const Sparse& a, Kind kind,
                                         const std::vector<double>& b,
                                         const std::vector<double>& x,
                                         const std::vector<double>& exact,
                                         double tau_r, double tau_a) {
  const long double threshold = Threshold(b, tau_r, tau_a);
  for (double v : x) {
    if (!std::isfinite(v)) {
      return ::testing::AssertionFailure() << "x is not finite";
    }
  }
  const Residual res = ResidualOf(a, b, x);
  const long double bound =
      (threshold * (1.0L + (static_cast<long double>(a.n) * 0x1p-52L))) +
      (5.0L * static_cast<long double>(UnitRoundoff<T>()) * res.s);
  if (!(res.r <= bound)) {
    return ::testing::AssertionFailure()
           << "residual " << static_cast<double>(res.r) << " > "
           << static_cast<double>(bound) << " (threshold "
           << static_cast<double>(threshold) << ")";
  }
  long double ee = 0.0L;
  for (std::size_t i = 0; i < x.size(); ++i) {
    const long double d =
        static_cast<long double>(x[i]) - static_cast<long double>(exact[i]);
    ee += d * d;
  }
  const long double error = std::sqrt(ee);
  const long double forward =
      static_cast<long double>(InverseBound(kind, a.n)) * res.r *
      (1.0L + 0x1p-40L);
  if (!(error <= forward)) {
    return ::testing::AssertionFailure()
           << "error " << static_cast<double>(error) << " > "
           << static_cast<double>(forward);
  }
  return ::testing::AssertionSuccess();
}

// ||v||_2 in long double.
inline double Norm2(const std::vector<double>& v) {
  long double s = 0.0L;
  for (double e : v) {
    s += static_cast<long double>(e) * static_cast<long double>(e);
  }
  return static_cast<double>(std::sqrt(s));
}

}  // namespace imce::internal_krylov_test

#endif  // IMCE_KERNELS_ALGEBRA_KRYLOV_TESTS_KRYLOV_TEST_SUPPORT_H_
