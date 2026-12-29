// SPDX-License-Identifier: Apache-2.0
// The preconditioners against exact reference matrices (CTX-K-PRECOND).
//
// For every case of precondition_cases.h (36: each preconditioner on small
// fixtures, the expected M computed in rational arithmetic by
// tests/references/precondition_cases.py) and for float and double:
// - the matrix applied by Apply() (its columns M e_j) matches the exact M
//   (precondition_test_support.h: |M_ij - R_ij| <= tol max |R|, tol 2^-40
//   double, 2^-16 float);
// - the report says kNone, row -1 and the stored entries the script
//   counts;
// - a case the script marks symmetric gives a symmetric applied operator;
// - Diagonal() equals the diagonal of the exact M (same tolerance);
// - Apply(kNo, 2, x, -1, y) gives 2 M x - y, and with beta = 0 a y full of
//   NaN does not reach the result;
// - two preconditioners made from the same matrix apply bit for bit the
//   same, and block Jacobi with block order 1 applies bit for bit as
//   Jacobi;
// - the preconditioner keeps its own copy: overwriting the matrix's values
//   after the factory leaves what it applies bit for bit unchanged;
// - an empty matrix, made by MakeCsr() with one offset or default
//   constructed (no offsets), gives every preconditioner of order 0 with
//   kNone, row -1 and 0 entries, and empty Apply() and Diagonal() succeed.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/approximate_inverse.h"
#include "imce/kernels/algebra/chebyshev.h"
#include "imce/kernels/algebra/incomplete_factorization.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/precondition.h"
#include "precondition_cases.h"
#include "precondition_test_support.h"

namespace imce {
namespace {

using precondition_cases::Case;
using precondition_cases::Cases;
using precondition_test::DenseOf;
using precondition_test::ExpectMatches;
using precondition_test::ExpectSymmetric;
using precondition_test::FixtureMatrix;
using precondition_test::FixtureNamed;
using precondition_test::HostVector;
using precondition_test::Tolerance;
using precondition_test::Values;

// The preconditioner of a case. `op` is the fixture's operator (Chebyshev).
template <class T>
std::unique_ptr<LinearOperator<T>> Build(const Case& c, const CsrMatrix<T>& a,
                                         const LinearOperator<T>& op,
                                         PreconditionerReport* report) {
  const std::string method = c.method;
  if (method == "jacobi") {
    Result<JacobiPreconditioner<T>> made = MakeJacobi<T>(a, report);
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<JacobiPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  if (method == "block_jacobi") {
    Result<BlockJacobiPreconditioner<T>> made =
        MakeBlockJacobi<T>(a, BlockJacobiOptions{c.block_size}, report);
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<BlockJacobiPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  if (method == "ssor") {
    Result<SsorPreconditioner<T>> made =
        MakeSsor<T>(a, SsorOptions<T>{static_cast<T>(c.omega)}, report);
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<SsorPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  if (method == "ilu0" || method == "ilut") {
    Result<IncompleteLuPreconditioner<T>> made =
        method == "ilu0"
            ? MakeIlu0<T>(a, report)
            : MakeIlut<T>(
                  a, IlutOptions<T>{static_cast<T>(c.drop_tolerance), c.fill},
                  report);
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<IncompleteLuPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  if (method == "ic0") {
    Result<IncompleteCholeskyPreconditioner<T>> made = MakeIc0<T>(a, report);
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<IncompleteCholeskyPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  if (method == "chebyshev") {
    Result<ChebyshevPreconditioner<T>> made = MakeChebyshev<T>(
        op, ChebyshevOptions<T>{static_cast<T>(c.lambda_min),
                                static_cast<T>(c.lambda_max), c.degree});
    EXPECT_TRUE(made.ok());
    return made.ok() ? std::make_unique<ChebyshevPreconditioner<T>>(
                           std::move(made).value())
                     : nullptr;
  }
  Result<SparseApproximateInverse<T>> made =
      MakeSparseApproximateInverse<T>(a, report);
  EXPECT_TRUE(made.ok());
  return made.ok() ? std::make_unique<SparseApproximateInverse<T>>(
                         std::move(made).value())
                   : nullptr;
}

std::string NameOf(const Case& c) {
  return std::string(c.method) + "/" + c.fixture + " (" +
         std::to_string(c.block_size) + ", " + std::to_string(c.omega) + ", " +
         std::to_string(c.drop_tolerance) + ", " + std::to_string(c.fill) +
         ", " + std::to_string(c.degree) + ")";
}

template <class T>
SparseOperator<T> OperatorOf(const CsrMatrix<T>& a) {
  Result<SparseOperator<T>> op = MakeSparseOperator<T>(a);
  EXPECT_TRUE(op.ok());
  return std::move(op).value();
}

template <class T>
class Fixtures : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(Fixtures, Scalars);

TYPED_TEST(Fixtures, MatchTheExactMatrices) {
  using T = TypeParam;
  ASSERT_EQ(Cases().size(), 38U);
  for (const Case& c : Cases()) {
    const std::string what = NameOf(c);
    const index_t n = FixtureNamed(c.fixture).n;
    const CsrMatrix<T> a = FixtureMatrix<T>(c.fixture);
    const SparseOperator<T> op = OperatorOf<T>(a);
    PreconditionerReport report;
    report.row = 77;
    report.entries = -5;
    report.failure = PreconditionerFailure::kRankDeficient;
    const std::unique_ptr<LinearOperator<T>> m = Build<T>(c, a, op, &report);
    ASSERT_NE(m, nullptr) << what;
    EXPECT_EQ(m->rows(), n) << what;
    EXPECT_EQ(m->cols(), n) << what;
    EXPECT_EQ(m->space(), MemorySpace::kHost) << what;
    const std::vector<double> dense = DenseOf<T>(*m);
    ExpectMatches<T>(dense, c.m, what);
    if (std::string(c.method) != "chebyshev") {
      EXPECT_EQ(report.failure, PreconditionerFailure::kNone) << what;
      EXPECT_EQ(report.row, -1) << what;
      EXPECT_EQ(report.entries, c.entries) << what;
    }
    if (c.symmetric) {
      ExpectSymmetric<T>(dense, n, c.m, what);
    }
  }
}

TYPED_TEST(Fixtures, DiagonalIsTheExactDiagonal) {
  using T = TypeParam;
  for (const Case& c : Cases()) {
    const std::string what = NameOf(c);
    const index_t n = FixtureNamed(c.fixture).n;
    const CsrMatrix<T> a = FixtureMatrix<T>(c.fixture);
    const SparseOperator<T> op = OperatorOf<T>(a);
    const std::unique_ptr<LinearOperator<T>> m = Build<T>(c, a, op, nullptr);
    ASSERT_NE(m, nullptr) << what;
    Array<T, 1> d = HostVector<T>(std::vector<double>(
        static_cast<std::size_t>(n), std::numeric_limits<double>::quiet_NaN()));
    ASSERT_TRUE(m->Diagonal(d.view()).ok()) << what;
    std::vector<double> got(static_cast<std::size_t>(n));
    std::vector<double> want(static_cast<std::size_t>(n));
    for (index_t i = 0; i < n; ++i) {
      got[static_cast<std::size_t>(i)] = static_cast<double>(d.view()(i));
      want[static_cast<std::size_t>(i)] =
          c.m[static_cast<std::size_t>((i * n) + i)];
    }
    // The tolerance is relative to the largest entry of M, as for M.
    const double bound = Tolerance<T>() * precondition_test::MaxAbs(c.m);
    for (std::size_t i = 0; i < got.size(); ++i) {
      ASSERT_TRUE(std::isfinite(got[i])) << what;
      EXPECT_LE(std::fabs(got[i] - want[i]), bound) << what << " " << i;
    }
  }
}

TYPED_TEST(Fixtures, ApplyScalesAndAdds) {
  using T = TypeParam;
  for (const Case& c : Cases()) {
    const std::string what = NameOf(c);
    const index_t n = FixtureNamed(c.fixture).n;
    const CsrMatrix<T> a = FixtureMatrix<T>(c.fixture);
    const SparseOperator<T> op = OperatorOf<T>(a);
    const std::unique_ptr<LinearOperator<T>> m = Build<T>(c, a, op, nullptr);
    ASSERT_NE(m, nullptr) << what;
    std::vector<double> x(static_cast<std::size_t>(n));
    std::vector<double> y0(static_cast<std::size_t>(n));
    for (index_t i = 0; i < n; ++i) {
      x[static_cast<std::size_t>(i)] = 1.0 + static_cast<double>(i % 3);
      y0[static_cast<std::size_t>(i)] = 0.5 - static_cast<double>(i);
    }
    Array<T, 1> xa = HostVector<T>(x);
    Array<T, 1> ya = HostVector<T>(y0);
    ASSERT_TRUE(
        m->Apply(Transpose::kNo, T{2}, xa.view(), T{-1}, ya.view()).ok())
        << what;
    Array<T, 1> yn = HostVector<T>(std::vector<double>(
        x.size(), std::numeric_limits<double>::quiet_NaN()));
    ASSERT_TRUE(m->Apply(Transpose::kNo, T{1}, xa.view(), T{0}, yn.view()).ok())
        << what;
    const std::vector<double> got = Values(ya);
    const std::vector<double> plain = Values(yn);
    for (index_t i = 0; i < n; ++i) {
      long double mx = 0.0L;
      long double scale = 0.0L;
      for (index_t j = 0; j < n; ++j) {
        const long double r = c.m[static_cast<std::size_t>((i * n) + j)];
        mx += r * x[static_cast<std::size_t>(j)];
        scale += std::fabs(r) * x[static_cast<std::size_t>(j)];
      }
      const auto k = static_cast<std::size_t>(i);
      const long double want = (2.0L * mx) - y0[k];
      const long double bound =
          Tolerance<T>() * ((2.0L * scale * static_cast<long double>(n)) +
                            std::fabs(static_cast<long double>(y0[k])));
      ASSERT_TRUE(std::isfinite(got[k])) << what;
      EXPECT_LE(std::fabs(got[k] - want), bound) << what << " " << i;
      ASSERT_TRUE(std::isfinite(plain[k])) << what;
      EXPECT_LE(std::fabs(plain[k] - mx),
                Tolerance<T>() * scale * static_cast<long double>(n))
          << what << " " << i;
    }
  }
}

template <class T>
auto Bits(const std::vector<double>& v) {
  std::vector<std::uint64_t> out;
  out.reserve(v.size());
  for (const double x : v) {
    out.push_back(std::bit_cast<std::uint64_t>(x));
  }
  return out;
}

TYPED_TEST(Fixtures, SameMatrixSameBits) {
  using T = TypeParam;
  for (const Case& c : Cases()) {
    const std::string what = NameOf(c);
    const CsrMatrix<T> a = FixtureMatrix<T>(c.fixture);
    const CsrMatrix<T> b = FixtureMatrix<T>(c.fixture);
    const SparseOperator<T> op = OperatorOf<T>(a);
    const std::unique_ptr<LinearOperator<T>> first =
        Build<T>(c, a, op, nullptr);
    const std::unique_ptr<LinearOperator<T>> second =
        Build<T>(c, b, op, nullptr);
    ASSERT_NE(first, nullptr) << what;
    ASSERT_NE(second, nullptr) << what;
    EXPECT_EQ(Bits<T>(DenseOf<T>(*first)), Bits<T>(DenseOf<T>(*second)))
        << what;
  }
}

TYPED_TEST(Fixtures, BlockOrderOneIsJacobi) {
  using T = TypeParam;
  for (const char* name : {"F1", "F2", "F3", "F4", "T4", "B3"}) {
    const CsrMatrix<T> a = FixtureMatrix<T>(name);
    Result<JacobiPreconditioner<T>> jacobi = MakeJacobi<T>(a);
    Result<BlockJacobiPreconditioner<T>> block =
        MakeBlockJacobi<T>(a, BlockJacobiOptions{1});
    ASSERT_TRUE(jacobi.ok()) << name;
    ASSERT_TRUE(block.ok()) << name;
    EXPECT_EQ(Bits<T>(DenseOf<T>(*jacobi)), Bits<T>(DenseOf<T>(*block)))
        << name;
  }
}

TYPED_TEST(Fixtures, KeepsItsOwnCopy) {
  using T = TypeParam;
  for (const Case& c : Cases()) {
    if (std::string(c.method) == "chebyshev") {
      continue;  // It applies its operator, which it does not copy.
    }
    const std::string what = NameOf(c);
    const CsrMatrix<T> a = FixtureMatrix<T>(c.fixture);
    const SparseOperator<T> op = OperatorOf<T>(a);
    const std::unique_ptr<LinearOperator<T>> m = Build<T>(c, a, op, nullptr);
    ASSERT_NE(m, nullptr) << what;
    const std::vector<double> before = DenseOf<T>(*m);
    for (index_t k = 0; k < a.entries(); ++k) {
      a.values()(k) = T{1000};
    }
    const std::vector<double> after = DenseOf<T>(*m);
    EXPECT_EQ(Bits<T>(after), Bits<T>(before)) << what;
    ExpectMatches<T>(after, c.m, what);
  }
}

template <class T>
void ExpectEmpty(const LinearOperator<T>& m, const std::string& what) {
  EXPECT_EQ(m.rows(), 0) << what;
  EXPECT_EQ(m.cols(), 0) << what;
  Array<T, 1> x = HostVector<T>({});
  Array<T, 1> y = HostVector<T>({});
  EXPECT_TRUE(m.Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).ok())
      << what;
  EXPECT_TRUE(m.Diagonal(y.view()).ok()) << what;
}

template <class T>
void ExpectEmptyReport(const PreconditionerReport& r, const std::string& what) {
  EXPECT_EQ(r.failure, PreconditionerFailure::kNone) << what;
  EXPECT_EQ(r.row, -1) << what;
  EXPECT_EQ(r.entries, 0) << what;
}

TYPED_TEST(Fixtures, EmptyMatrices) {
  using T = TypeParam;
  const CsrMatrix<T> made = precondition_test::Csr<T>(0, 0, {});
  const CsrMatrix<T> plain;
  for (const CsrMatrix<T>* a : {&made, &plain}) {
    const std::string kind = a == &made ? "made " : "default ";
    const Case c{"", "", 1, 1.0, 0.0, 2, 1.0, 2.0, 3, {}, 0, false};
    for (const char* method : {"jacobi", "block_jacobi", "ssor", "ilu0", "ilut",
                               "ic0", "spai", "chebyshev"}) {
      Case named = c;
      named.method = method;
      PreconditionerReport report{PreconditionerFailure::kZeroPivot, 5, 5};
      const SparseOperator<T> op = OperatorOf<T>(*a);
      const std::unique_ptr<LinearOperator<T>> m =
          Build<T>(named, *a, op, &report);
      ASSERT_NE(m, nullptr) << kind << method;
      if (std::string(method) != "chebyshev") {  // It has no report.
        ExpectEmptyReport<T>(report, kind + method);
      }
      ExpectEmpty<T>(*m, kind + method);
    }
  }
}

}  // namespace
}  // namespace imce
