// SPDX-License-Identifier: Apache-2.0
// Convergence of every Krylov method with left and right preconditioning
// and relative and absolute criteria (CTX-K-KRYLOV A1), in host memory, for
// float and double.
//
// Each case solves A x = b, b = A x* exact, from x = 0 (and from a nonzero
// start) on the matrices of krylov_test_support.h (n = 64) and checks with
// CheckSolution() the residual and the forward error against the
// closed-form bound of ||A^{-1}||_2, and that the report says converged
// with the threshold max(tau_a, tau_r ||b||_2) and the true residual it
// returned.
// - PCG, MINRES and SYMMLQ on kSpd, MINRES and SYMMLQ also on kIndefinite,
//   with no preconditioner, Jacobi on the left, and Jacobi on the right;
// - GMRES(20), flexible GMRES(20), BiCGSTAB, BiCGSTAB(2), CGS and TFQMR on
//   kNonsymmetric and kSpd with no preconditioner, Jacobi on the left,
//   Jacobi on the right, and Jacobi on the left with diag(1/(1 + i mod 3))
//   on the right;
// - each with the relative criterion (tau_r = 1e-10 double, 1e-4 float,
//   tau_a = 0) and the absolute one (tau_r = 0, tau_a = 1e-9 double, 1e-3
//   float).
// Further cases: restarted GMRES(5) needs several cycles; BiCGSTAB(l) for
// l = 1, 2, 4; flexible GMRES with a preconditioner that changes at every
// application; a left preconditioner that scales the residual unevenly
// (diag(2^-8, 1, ...)), where the cycle's recursive target and the true
// residual differ, still converges on the true residual (GMRES needs a
// second cycle there); and the counts of
// the report equal the applications that counting operators observe.
#include <gtest/gtest.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "krylov_test_support.h"

namespace imce {
namespace {

using internal_krylov_test::AllMethods;
using internal_krylov_test::CheckSolution;
using internal_krylov_test::Fetch;
using internal_krylov_test::IsSymmetricMethod;
using internal_krylov_test::Jacobi;
using internal_krylov_test::Kind;
using internal_krylov_test::KindName;
using internal_krylov_test::MethodName;
using internal_krylov_test::Norm2;
using internal_krylov_test::OperatorOf;
using internal_krylov_test::Problem;
using internal_krylov_test::RightHandSide;
using internal_krylov_test::Scaling;
using internal_krylov_test::Solution;
using internal_krylov_test::Sparse;
using internal_krylov_test::Vector;

constexpr index_t kOrder = 64;

enum class Side : std::uint8_t { kNone, kLeft, kRight, kBoth };

std::string SideName(Side s) {
  switch (s) {
    case Side::kNone:
      return "none";
    case Side::kLeft:
      return "left";
    case Side::kRight:
      return "right";
    case Side::kBoth:
      return "both";
  }
  return "?";
}

template <class T>
class KrylovMethods : public ::testing::Test {};
TYPED_TEST_SUITE(KrylovMethods, internal_krylov_test::ScalarTypes);

template <class T>
double RelativeTolerance() {
  return std::same_as<T, float> ? 1e-4 : 1e-10;
}

template <class T>
double AbsoluteTolerance() {
  return std::same_as<T, float> ? 1e-3 : 1e-9;
}

// One solve and its checks; `start` scales a nonzero initial guess (0 for
// x = 0).
template <class T>
void SolveAndCheck(KrylovMethod method, Kind kind, Side side, bool relative,
                   double start, std::int64_t restart = 20,
                   std::int64_t l = 2) {
  SCOPED_TRACE(MethodName(method) + " " + KindName(kind) + " side " +
               SideName(side) + (relative ? " relative" : " absolute") +
               " start " + std::to_string(start));
  const Sparse a = Problem(kind, kOrder);
  const std::vector<double> exact = Solution(kOrder);
  const std::vector<double> b = RightHandSide(a, exact);
  const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
  const SparseOperator<T> jacobi = OperatorOf<T>(Jacobi(a), MemorySpace::kHost);
  const SparseOperator<T> scaling =
      OperatorOf<T>(Scaling(kOrder), MemorySpace::kHost);
  Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
  std::vector<double> x0(static_cast<std::size_t>(kOrder));
  for (std::size_t i = 0; i < x0.size(); ++i) {
    x0[i] = start * static_cast<double>((i % 3) + 1);
  }
  Array<T, 1> x = Vector<T>(x0, MemorySpace::kHost);
  KrylovOptions<T> options;
  options.method = method;
  options.relative_tolerance = relative ? RelativeTolerance<T>() : 0.0;
  options.absolute_tolerance = relative ? 0.0 : AbsoluteTolerance<T>();
  options.max_iterations = 5000;
  options.restart = restart;
  options.l = l;
  if (side == Side::kLeft || side == Side::kBoth) {
    options.left = &jacobi;
  }
  if (side == Side::kRight) {
    options.right = &jacobi;
  }
  if (side == Side::kBoth) {
    options.right = &scaling;
  }
  KrylovReport report;
  const Status status =
      SolveKrylov<T>(op, bv.view(), x.view(), options, report);
  ASSERT_TRUE(status.ok()) << status.message() << " outcome "
                           << static_cast<int>(report.outcome) << " breakdown "
                           << static_cast<int>(report.breakdown) << " residual "
                           << report.residual_norm << " iterations "
                           << report.iterations;
  EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
  EXPECT_EQ(report.breakdown, KrylovBreakdown::kNone);
  const double expected_threshold =
      relative ? RelativeTolerance<T>() * Norm2(b) : AbsoluteTolerance<T>();
  EXPECT_NEAR(report.threshold, expected_threshold, 1e-6 * expected_threshold);
  EXPECT_LE(report.residual_norm, report.threshold);
  EXPECT_GE(report.cycles, 1);
  EXPECT_GE(report.iterations, 1);
  const std::vector<double> got = Fetch(x);
  EXPECT_TRUE(CheckSolution<T>(a, kind, b, got, exact, report.threshold));
}

TYPED_TEST(KrylovMethods, SymmetricMethodsConvergeOnBothSides) {
  using T = TypeParam;
  for (KrylovMethod method :
       {KrylovMethod::kPcg, KrylovMethod::kMinres, KrylovMethod::kSymmlq}) {
    for (Side side : {Side::kNone, Side::kLeft, Side::kRight}) {
      for (bool relative : {true, false}) {
        SolveAndCheck<T>(method, Kind::kSpd, side, relative, 0.0);
        SolveAndCheck<T>(method, Kind::kSpd, side, relative, 0.5);
        if (method != KrylovMethod::kPcg) {
          SolveAndCheck<T>(method, Kind::kIndefinite, side, relative, 0.0);
          SolveAndCheck<T>(method, Kind::kIndefinite, side, relative, 0.5);
        }
      }
    }
  }
}

TYPED_TEST(KrylovMethods, NonsymmetricMethodsConvergeOnBothSides) {
  using T = TypeParam;
  for (KrylovMethod method : AllMethods()) {
    if (IsSymmetricMethod(method)) {
      continue;
    }
    for (Side side : {Side::kNone, Side::kLeft, Side::kRight, Side::kBoth}) {
      for (bool relative : {true, false}) {
        for (Kind kind : {Kind::kNonsymmetric, Kind::kSpd}) {
          SolveAndCheck<T>(method, kind, side, relative, 0.0);
          SolveAndCheck<T>(method, kind, side, relative, 0.5);
        }
      }
    }
  }
}

TYPED_TEST(KrylovMethods, BicgstabLForSeveralL) {
  using T = TypeParam;
  for (std::int64_t l : {1, 2, 4}) {
    SCOPED_TRACE(l);
    for (Side side : {Side::kNone, Side::kLeft, Side::kRight, Side::kBoth}) {
      SolveAndCheck<T>(KrylovMethod::kBicgstabL, Kind::kNonsymmetric, side,
                       true, 0.0, 20, l);
    }
  }
}

TYPED_TEST(KrylovMethods, RestartedGmresTakesSeveralCycles) {
  using T = TypeParam;
  const Sparse a = Problem(Kind::kNonsymmetric, kOrder);
  const std::vector<double> exact = Solution(kOrder);
  const std::vector<double> b = RightHandSide(a, exact);
  const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
  for (KrylovMethod method :
       {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres}) {
    SCOPED_TRACE(MethodName(method));
    Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
    Array<T, 1> x =
        Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = method;
    options.restart = 5;
    options.relative_tolerance = RelativeTolerance<T>();
    options.max_iterations = 5000;
    KrylovReport report;
    ASSERT_TRUE(SolveKrylov<T>(op, bv.view(), x.view(), options, report).ok());
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    EXPECT_GE(report.cycles, 2);
    // A cycle of GMRES(5) takes at most 5 iterations.
    EXPECT_LE(report.iterations, 5 * report.cycles);
    EXPECT_TRUE(CheckSolution<T>(a, Kind::kNonsymmetric, b, Fetch(x), exact,
                                 report.threshold));
  }
}

// A right preconditioner that is a different matrix at each application:
// diag(1 / a_ii) times 1, 2 or 4 in turn (counted by the callback).
template <class T>
struct VaryingJacobi {
  const SparseOperator<T>* jacobi;
  std::int64_t* calls;
  Status operator()(Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    const auto factor = static_cast<T>(std::int64_t{1} << (*calls % 3));
    ++*calls;
    return jacobi->Apply(trans, factor, x, T{0}, y);
  }
};

TYPED_TEST(KrylovMethods, FlexibleGmresTakesAVaryingPreconditioner) {
  using T = TypeParam;
  const Sparse a = Problem(Kind::kNonsymmetric, kOrder);
  const std::vector<double> exact = Solution(kOrder);
  const std::vector<double> b = RightHandSide(a, exact);
  const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
  const SparseOperator<T> jacobi = OperatorOf<T>(Jacobi(a), MemorySpace::kHost);
  std::int64_t calls = 0;
  Result<CallbackOperator<T, VaryingJacobi<T>, NoDiagonal>> varying =
      MakeCallbackOperator<T>(kOrder, kOrder, MemorySpace::kHost,
                              VaryingJacobi<T>{&jacobi, &calls});
  ASSERT_TRUE(varying.ok());
  Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
  Array<T, 1> x =
      Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
  KrylovOptions<T> options;
  options.method = KrylovMethod::kFlexibleGmres;
  options.right = &*varying;
  options.restart = 30;
  options.relative_tolerance = RelativeTolerance<T>();
  KrylovReport report;
  ASSERT_TRUE(SolveKrylov<T>(op, bv.view(), x.view(), options, report).ok());
  EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
  EXPECT_EQ(report.preconditioner_applications, calls);
  EXPECT_GE(calls, 3);  // every factor was used
  EXPECT_TRUE(CheckSolution<T>(a, Kind::kNonsymmetric, b, Fetch(x), exact,
                               report.threshold));
}

TYPED_TEST(KrylovMethods, UnevenLeftPreconditionerConvergesOnTrueResidual) {
  using T = TypeParam;
  const Sparse a = Problem(Kind::kNonsymmetric, kOrder);
  const std::vector<double> exact = Solution(kOrder);
  const std::vector<double> b = RightHandSide(a, exact);
  const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
  std::vector<double> d(static_cast<std::size_t>(kOrder), 1.0);
  d[0] = 0x1p-8;
  const SparseOperator<T> uneven =
      OperatorOf<T>(internal_krylov_test::Diagonal(d), MemorySpace::kHost);
  for (KrylovMethod method : AllMethods()) {
    if (IsSymmetricMethod(method)) {
      continue;
    }
    SCOPED_TRACE(MethodName(method));
    Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
    Array<T, 1> x =
        Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = method;
    options.left = &uneven;
    options.relative_tolerance = RelativeTolerance<T>();
    options.max_iterations = 5000;
    KrylovReport report;
    const Status status =
        SolveKrylov<T>(op, bv.view(), x.view(), options, report);
    ASSERT_TRUE(status.ok()) << status.message();
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    if (method == KrylovMethod::kGmres) {
      // The cycle's recursive target was met before the true residual was:
      // a new cycle started from the true residual.
      EXPECT_GE(report.cycles, 2);
    }
    EXPECT_TRUE(CheckSolution<T>(a, Kind::kNonsymmetric, b, Fetch(x), exact,
                                 report.threshold));
  }
}

// An operator that counts its applications.
template <class T>
struct Counting {
  const LinearOperator<T>* inner;
  std::int64_t* calls;
  Status operator()(Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    ++*calls;
    return inner->Apply(trans, T{1}, x, T{0}, y);
  }
};

TYPED_TEST(KrylovMethods, ReportCountsEveryApplication) {
  using T = TypeParam;
  const Sparse a = Problem(Kind::kNonsymmetric, kOrder);
  const Sparse spd = Problem(Kind::kSpd, kOrder);
  const std::vector<double> exact = Solution(kOrder);
  for (KrylovMethod method : AllMethods()) {
    SCOPED_TRACE(MethodName(method));
    const Sparse& m = IsSymmetricMethod(method) ? spd : a;
    const std::vector<double> b = RightHandSide(m, exact);
    const SparseOperator<T> op = OperatorOf<T>(m, MemorySpace::kHost);
    const SparseOperator<T> jacobi =
        OperatorOf<T>(Jacobi(m), MemorySpace::kHost);
    std::int64_t a_calls = 0;
    std::int64_t left_calls = 0;
    std::int64_t right_calls = 0;
    auto counted_a = MakeCallbackOperator<T>(kOrder, kOrder, MemorySpace::kHost,
                                             Counting<T>{&op, &a_calls});
    auto counted_left = MakeCallbackOperator<T>(
        kOrder, kOrder, MemorySpace::kHost, Counting<T>{&jacobi, &left_calls});
    auto counted_right = MakeCallbackOperator<T>(
        kOrder, kOrder, MemorySpace::kHost, Counting<T>{&jacobi, &right_calls});
    ASSERT_TRUE(counted_a.ok() && counted_left.ok() && counted_right.ok());
    Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
    Array<T, 1> x =
        Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = method;
    options.left = &*counted_left;
    if (!IsSymmetricMethod(method)) {
      options.right = &*counted_right;
    }
    options.relative_tolerance = RelativeTolerance<T>();
    KrylovReport report;
    ASSERT_TRUE(
        SolveKrylov<T>(*counted_a, bv.view(), x.view(), options, report).ok());
    EXPECT_EQ(report.operator_applications, a_calls);
    EXPECT_EQ(report.preconditioner_applications, left_calls + right_calls);
    EXPECT_GT(left_calls, 0);
    // At least one application per iteration, plus the true residuals of
    // the start and of every cycle.
    EXPECT_GE(a_calls, report.iterations + report.cycles + 1);
  }
}

TYPED_TEST(KrylovMethods, EmptySystemAndExactStartConvergeAtOnce) {
  using T = TypeParam;
  for (KrylovMethod method : AllMethods()) {
    SCOPED_TRACE(MethodName(method));
    // n = 0.
    const Sparse empty{0, {}};
    const SparseOperator<T> op0 = OperatorOf<T>(empty, MemorySpace::kHost);
    Array<T, 1> b0 = Vector<T>({}, MemorySpace::kHost);
    Array<T, 1> x0 = Vector<T>({}, MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = method;
    KrylovReport report;
    ASSERT_TRUE(
        SolveKrylov<T>(op0, b0.view(), x0.view(), options, report).ok());
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    EXPECT_EQ(report.iterations, 0);
    EXPECT_EQ(report.cycles, 0);
    // x = x* exactly: the true residual is 0.
    const Sparse a = Problem(Kind::kSpd, kOrder);
    const std::vector<double> exact = Solution(kOrder);
    const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
    Array<T, 1> bv = Vector<T>(RightHandSide(a, exact), MemorySpace::kHost);
    Array<T, 1> x = Vector<T>(exact, MemorySpace::kHost);
    options.max_iterations = 0;
    KrylovReport at_once;
    ASSERT_TRUE(SolveKrylov<T>(op, bv.view(), x.view(), options, at_once).ok());
    EXPECT_EQ(at_once.outcome, KrylovOutcome::kConverged);
    EXPECT_EQ(at_once.iterations, 0);
    EXPECT_EQ(at_once.residual_norm, 0.0);
    EXPECT_EQ(Fetch(x), exact);
  }
}

}  // namespace
}  // namespace imce
