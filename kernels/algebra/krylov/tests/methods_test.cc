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
// - each from x = 0 and from x_i = 0.5 (1 + i mod 3), with four criteria:
//   the relative one (tau_r = 1e-10 double, 1e-4 float, tau_a = 0), the
//   absolute one (tau_r = 0, tau_a = 1e-9 double, 1e-3 float), and both
//   tolerances with tau_r as above and tau_a = tau_r ||b||_2 / 8 (the
//   relative term decides) or tau_r ||b||_2 * 8 (the absolute one does).
// The threshold theta = max(tau_a, tau_r ||b||_2) of every bound is
// computed by the test from the tolerances and b (CheckSolution), and the
// reported threshold is checked against it separately (CheckThreshold).
// Further cases: restarted GMRES(5) needs several cycles; BiCGSTAB(l) for
// l = 1, 2, 4; flexible GMRES with a preconditioner that changes at every
// application; a left preconditioner that scales the residual unevenly
// (diag(2^-8, 1, ...)), where the cycle's recursive target and the true
// residual differ, still converges on the true residual (GMRES(64) needs a
// second cycle there in fewer than 64 iterations, so its first cycle ended
// at its target); the counts of the report equal the applications that
// counting operators observe, every preconditioner given being applied;
// and a fixed right preconditioner changes the outcome where ignoring it
// would not converge: with M_R = [[1, 1], [1, 2]] BiCGSTAB, BiCGSTAB(l),
// CGS and TFQMR solve [[0, 1], [1, 0]] x = (1, 0), on which they break down
// at their first pivot without it (breakdown_test.cc), and with
// M_R = A^{-1} = [[0, -1], [1, 0]] GMRES(1) and flexible GMRES(1) solve
// [[0, 1], [-1, 0]] x = (1, 0) in one iteration, where they stagnate
// without it; each solution x = (0, 1) to the residual bound of
// CheckSolution and ||x - x*||_2 <= R (1 + 2^-40) (||A^{-1}||_2 = 1).
#include <gtest/gtest.h>

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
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
using internal_krylov_test::CheckThreshold;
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

// Which criterion a case uses: one tolerance alone, or both with the
// relative or the absolute term the larger (by a factor of 8).
enum class Criterion : std::uint8_t {
  kRelative,
  kAbsolute,
  kRelativeWins,
  kAbsoluteWins
};

constexpr Criterion kCriteria[] = {Criterion::kRelative, Criterion::kAbsolute,
                                   Criterion::kRelativeWins,
                                   Criterion::kAbsoluteWins};

std::string CriterionName(Criterion c) {
  switch (c) {
    case Criterion::kRelative:
      return "relative";
    case Criterion::kAbsolute:
      return "absolute";
    case Criterion::kRelativeWins:
      return "both, relative larger";
    case Criterion::kAbsoluteWins:
      return "both, absolute larger";
  }
  return "?";
}

template <class T>
double AbsoluteTolerance() {
  return std::same_as<T, float> ? 1e-3 : 1e-9;
}

// (tau_r, tau_a) of a criterion for the right-hand side b.
template <class T>
std::pair<double, double> Tolerances(Criterion c,
                                     const std::vector<double>& b) {
  const double relative = RelativeTolerance<T>();
  switch (c) {
    case Criterion::kRelative:
      return {relative, 0.0};
    case Criterion::kAbsolute:
      return {0.0, AbsoluteTolerance<T>()};
    case Criterion::kRelativeWins:
      return {relative, relative * Norm2(b) / 8.0};
    case Criterion::kAbsoluteWins:
      return {relative, relative * Norm2(b) * 8.0};
  }
  return {0.0, 0.0};
}

// One solve and its checks; `start` scales a nonzero initial guess (0 for
// x = 0).
template <class T>
void SolveAndCheck(KrylovMethod method, Kind kind, Side side,
                   Criterion criterion, double start, std::int64_t restart = 20,
                   std::int64_t l = 2) {
  SCOPED_TRACE(MethodName(method) + " " + KindName(kind) + " side " +
               SideName(side) + " " + CriterionName(criterion) + " start " +
               std::to_string(start));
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
  const auto [tau_r, tau_a] = Tolerances<T>(criterion, b);
  options.relative_tolerance = tau_r;
  options.absolute_tolerance = tau_a;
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
  EXPECT_TRUE(CheckThreshold(report.threshold, b, tau_r, tau_a));
  EXPECT_LE(report.residual_norm, report.threshold);
  EXPECT_GE(report.cycles, 1);
  EXPECT_GE(report.iterations, 1);
  const std::vector<double> got = Fetch(x);
  EXPECT_TRUE(CheckSolution<T>(a, kind, b, got, exact, tau_r, tau_a));
}

TYPED_TEST(KrylovMethods, SymmetricMethodsConvergeOnBothSides) {
  using T = TypeParam;
  for (KrylovMethod method :
       {KrylovMethod::kPcg, KrylovMethod::kMinres, KrylovMethod::kSymmlq}) {
    for (Side side : {Side::kNone, Side::kLeft, Side::kRight}) {
      for (Criterion criterion : kCriteria) {
        SolveAndCheck<T>(method, Kind::kSpd, side, criterion, 0.0);
        SolveAndCheck<T>(method, Kind::kSpd, side, criterion, 0.5);
        if (method != KrylovMethod::kPcg) {
          SolveAndCheck<T>(method, Kind::kIndefinite, side, criterion, 0.0);
          SolveAndCheck<T>(method, Kind::kIndefinite, side, criterion, 0.5);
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
      for (Criterion criterion : kCriteria) {
        for (Kind kind : {Kind::kNonsymmetric, Kind::kSpd}) {
          SolveAndCheck<T>(method, kind, side, criterion, 0.0);
          SolveAndCheck<T>(method, kind, side, criterion, 0.5);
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
                       Criterion::kRelative, 0.0, 20, l);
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
                                 RelativeTolerance<T>(), 0.0));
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
                               RelativeTolerance<T>(), 0.0));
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
    options.restart = kOrder;  // a cycle of GMRES ends at its target first
    KrylovReport report;
    const Status status =
        SolveKrylov<T>(op, bv.view(), x.view(), options, report);
    ASSERT_TRUE(status.ok()) << status.message();
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    if (method == KrylovMethod::kGmres) {
      // The cycle's recursive target was met before the true residual was:
      // a new cycle started from the true residual. With m = n = 64 a
      // restart needs 64 iterations in one cycle, so fewer than 64 in all
      // shows that the first cycle ended at its target, not at a restart.
      EXPECT_GE(report.cycles, 2);
      EXPECT_LT(report.iterations, kOrder);
    }
    EXPECT_TRUE(CheckSolution<T>(a, Kind::kNonsymmetric, b, Fetch(x), exact,
                                 RelativeTolerance<T>(), 0.0));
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
    if (!IsSymmetricMethod(method)) {
      EXPECT_GT(right_calls, 0);  // the right preconditioner was used
    }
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
    EXPECT_EQ(at_once.cycles, 0);
    EXPECT_EQ(at_once.residual_norm, 0.0);
    EXPECT_EQ(Fetch(x), exact);
  }
}

// KrylovResidualNorm::kScaled (m sqrt(sum (r_j/m)^2), on the host): PCG on
// kSpd, GMRES(20), BiCGSTAB and TFQMR on kNonsymmetric converge with
// tau_r as in the file comment; the reported threshold is theta to
// (n + 2) 2^-52 relative (the scaled and the plain evaluation of ||b||
// differ by rounding only), the solution passes CheckSolution(), and the
// reported residual norm is the residual R of the returned x (long
// double) to (n + 2) 2^-52 R + 5 u S.
TYPED_TEST(KrylovMethods, ScaledResidualNorm) {
  using T = TypeParam;
  struct ScaledCase {
    KrylovMethod method;
    Kind kind;
  };
  for (const ScaledCase c :
       {ScaledCase{KrylovMethod::kPcg, Kind::kSpd},
        ScaledCase{KrylovMethod::kGmres, Kind::kNonsymmetric},
        ScaledCase{KrylovMethod::kBicgstab, Kind::kNonsymmetric},
        ScaledCase{KrylovMethod::kTfqmr, Kind::kNonsymmetric}}) {
    SCOPED_TRACE(MethodName(c.method));
    const Sparse a = Problem(c.kind, kOrder);
    const std::vector<double> exact = Solution(kOrder);
    const std::vector<double> b = RightHandSide(a, exact);
    const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
    Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
    Array<T, 1> x =
        Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = c.method;
    options.relative_tolerance = RelativeTolerance<T>();
    options.max_iterations = 5000;
    options.residual_norm = KrylovResidualNorm::kScaled;
    KrylovReport report;
    const Status status =
        SolveKrylov<T>(op, bv.view(), x.view(), options, report);
    ASSERT_TRUE(status.ok()) << status.message();
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    EXPECT_TRUE(
        CheckThreshold(report.threshold, b, RelativeTolerance<T>(), 0.0));
    const std::vector<double> got = Fetch(x);
    EXPECT_TRUE(CheckSolution<T>(a, c.kind, b, got, exact,
                                 RelativeTolerance<T>(), 0.0));
    const internal_krylov_test::Residual res =
        internal_krylov_test::ResidualOf(a, b, got);
    EXPECT_LE(
        std::fabs(static_cast<long double>(report.residual_norm) - res.r),
        (res.r * static_cast<long double>(kOrder + 2) * 0x1p-52L) +
            (5.0L *
             static_cast<long double>(internal_krylov_test::UnitRoundoff<T>()) *
             res.s));
  }
}

// A fixed right preconditioner that the methods must apply (file comment).
TYPED_TEST(KrylovMethods, RightPreconditionerChangesTheOutcome) {
  using T = TypeParam;
  struct RightCase {
    KrylovMethod method;
    Sparse a;
    Sparse m;
    std::int64_t restart;
  };
  const Sparse swap{2, {{{1, 1.0}}, {{0, 1.0}}}};
  const Sparse spd{2, {{{0, 1.0}, {1, 1.0}}, {{0, 1.0}, {1, 2.0}}}};
  const Sparse rotation{2, {{{1, 1.0}}, {{0, -1.0}}}};
  const Sparse inverse{2, {{{1, -1.0}}, {{0, 1.0}}}};
  std::vector<RightCase> cases;
  for (KrylovMethod method : {KrylovMethod::kBicgstab, KrylovMethod::kBicgstabL,
                              KrylovMethod::kCgs, KrylovMethod::kTfqmr}) {
    cases.push_back({method, swap, spd, 30});
  }
  for (KrylovMethod method :
       {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres}) {
    cases.push_back({method, rotation, inverse, 1});
  }
  const std::vector<double> b{1.0, 0.0};
  const std::vector<double> exact{0.0, 1.0};
  for (const RightCase& c : cases) {
    SCOPED_TRACE(MethodName(c.method));
    const SparseOperator<T> op = OperatorOf<T>(c.a, MemorySpace::kHost);
    const SparseOperator<T> m = OperatorOf<T>(c.m, MemorySpace::kHost);
    Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
    Array<T, 1> x = Vector<T>({0.0, 0.0}, MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = c.method;
    options.right = &m;
    options.restart = c.restart;
    options.relative_tolerance = RelativeTolerance<T>();
    options.max_iterations = 100;
    KrylovReport report;
    const Status status =
        SolveKrylov<T>(op, bv.view(), x.view(), options, report);
    ASSERT_TRUE(status.ok()) << status.message() << " breakdown "
                             << static_cast<int>(report.breakdown);
    EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
    EXPECT_GT(report.preconditioner_applications, 0);
    if (c.restart == 1) {
      EXPECT_EQ(report.iterations, 1);  // B = A M_R = I
    }
    // ||A^{-1}||_2 = 1 for both matrices: Kind::kSpd's bound is not used.
    const internal_krylov_test::Residual res =
        internal_krylov_test::ResidualOf(c.a, b, Fetch(x));
    const long double theta =
        internal_krylov_test::Threshold(b, RelativeTolerance<T>(), 0.0);
    EXPECT_LE(
        res.r,
        (theta * (1.0L + (2.0L * 0x1p-52L))) +
            (5.0L *
             static_cast<long double>(internal_krylov_test::UnitRoundoff<T>()) *
             res.s));
    const std::vector<double> got = Fetch(x);
    const long double e0 = static_cast<long double>(got[0]) - exact[0];
    const long double e1 = static_cast<long double>(got[1]) - exact[1];
    EXPECT_LE(std::sqrt((e0 * e0) + (e1 * e1)), res.r * (1.0L + 0x1p-40L));
  }
}

}  // namespace
}  // namespace imce
