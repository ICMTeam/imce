// SPDX-License-Identifier: Apache-2.0
// Every outcome and every breakdown that SolveKrylov() reports, each by
// name (CTX-K-KRYLOV A1), for float and double in host memory.
//
// The breakdown cases are small integer systems on which the quantity a
// method divides by is exactly 0. They were found, and checked, by
// tests/references/breakdown_cases.py, which runs the recurrences of
// krylov.h in exact rational arithmetic and uses no IMCE code: the
// rational recurrence quantities that decide the breakdowns (see the
// script for the list), with every product and partial sum that forms
// them, are dyadic rationals with numerator and denominator below 2^20, so
// float and double compute them exactly in any order. Not exact, and not
// claimed exact: the Euclidean norms and cycle targets (square roots) and
// TFQMR's quasi-minimal-residual part, which the script computes in
// 50-digit decimals. Each case's returned x is compared with the script's
// iterate: exactly, or for TFQMR within 1e-5 relative. The others are
// built by hand:
// - PCG on diag(1, -1), b = (1, 1): p^T A p = 0 (kNotPositiveDefinite);
// - PCG on I with M = diag(1, -1), b = (1, 1): r^T M r = 0; MINRES and
//   SYMMLQ on I with M = diag(1, -2): r^T M r = -1
//   (kPreconditionerNotPositiveDefinite), on either side;
// - MINRES, SYMMLQ, GMRES and flexible GMRES on the zero matrix, b = (1, 0):
//   alpha_1 = beta_2 = 0, a zero gamma_1, a singular T_1 and a zero h_11
//   (kSingular); the non-symmetric methods with the zero matrix as left
//   preconditioner: M_L r_0 = 0 (kSingular);
// - BiCGSTAB, BiCGSTAB(l), CGS and TFQMR on [[0, 1], [1, 0]], b = (1, 0):
//   rhat^T A rhat = 0 at the first step (kPivot);
// - every method with an operator whose second and later applications
//   write NaN (kNotFinite inside the cycle), and one whose first does (the
//   initial true residual, kNotFinite before any cycle);
// - kIterationLimit after max_iterations = 1 and 0 on the matrices of
//   krylov_test_support.h, every method; and after max_iterations = 1 on
//   A = diag(1, 3), b = (1, 1), where the first iterates are derived by
//   hand (below);
// - kStagnation: GMRES(1) and flexible GMRES(1) on [[0, 1], [-1, 0]],
//   b = (1, 0), where the one Arnoldi direction A b is orthogonal to b and
//   the cycle makes no progress;
// - a BiCGSTAB breakdown (kBiorthogonality) after which the true residual
//   meets the threshold, reported as convergence (the case of the script).
// Each failure returns kNumerical, and x then holds the last iterate: its
// residual recomputed by the test equals KrylovReport::residual_norm (to
// 1e-5 relative, or exactly 0 against 0).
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
#include "imce/foundation/array/scalars/read_only_view.h"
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
using internal_krylov_test::Fetch;
using internal_krylov_test::IsSymmetricMethod;
using internal_krylov_test::Kind;
using internal_krylov_test::MethodName;
using internal_krylov_test::OperatorOf;
using internal_krylov_test::Problem;
using internal_krylov_test::ResidualOf;
using internal_krylov_test::RightHandSide;
using internal_krylov_test::Solution;
using internal_krylov_test::Sparse;
using internal_krylov_test::Vector;

template <class T>
class KrylovBreakdowns : public ::testing::Test {};
TYPED_TEST_SUITE(KrylovBreakdowns, internal_krylov_test::ScalarTypes);

// A dense matrix as a Sparse one (every entry stored, zeros included).
Sparse Dense(const std::vector<std::vector<double>>& rows) {
  Sparse a{static_cast<index_t>(rows.size()),
           std::vector<std::vector<std::pair<index_t, double>>>(rows.size())};
  for (std::size_t i = 0; i < rows.size(); ++i) {
    for (std::size_t j = 0; j < rows[i].size(); ++j) {
      a.rows[i].emplace_back(static_cast<index_t>(j), rows[i][j]);
    }
  }
  return a;
}

// A case; made by MakeCase() (no aggregate initialisation, whose omitted
// members the compilers' -Wmissing-field-initializers would report).
struct Case {
  std::string name;
  KrylovMethod method = KrylovMethod::kPcg;
  Sparse a;
  std::vector<double> b;
  std::vector<double> left;   // the diagonal of M_L; empty for none
  std::vector<double> right;  // the diagonal of M_R; empty for none
  KrylovOutcome outcome = KrylovOutcome::kNotRun;
  KrylovBreakdown breakdown = KrylovBreakdown::kNone;
  double absolute = 0.0;
  std::int64_t max_iterations = 100;
  std::int64_t restart = 30;
  // The iterate x expected at the end (empty: not checked), exactly, or
  // within 1e-5 relative (2-norm) when `close`.
  std::vector<double> iterate;
  bool close = false;
  std::int64_t l = 2;
  std::int64_t cycles = -1;  // the cycles expected; -1: not checked
};

Case MakeCase(std::string name, KrylovMethod method, Sparse a,
              std::vector<double> b, std::vector<double> left,
              std::vector<double> right, KrylovOutcome outcome,
              KrylovBreakdown breakdown) {
  Case c;
  c.name = std::move(name);
  c.method = method;
  c.a = std::move(a);
  c.b = std::move(b);
  c.left = std::move(left);
  c.right = std::move(right);
  c.outcome = outcome;
  c.breakdown = breakdown;
  return c;
}

// Solves the case and checks the outcome, the status and that x is the
// last iterate the report describes.
template <class T>
void Run(const Case& c) {
  SCOPED_TRACE(c.name + " " + MethodName(c.method));
  const SparseOperator<T> op = OperatorOf<T>(c.a, MemorySpace::kHost);
  const auto n = static_cast<std::size_t>(c.a.n);
  const SparseOperator<T> left =
      OperatorOf<T>(internal_krylov_test::Diagonal(
                        c.left.empty() ? std::vector<double>(n, 1.0) : c.left),
                    MemorySpace::kHost);
  const SparseOperator<T> right = OperatorOf<T>(
      internal_krylov_test::Diagonal(
          c.right.empty() ? std::vector<double>(n, 1.0) : c.right),
      MemorySpace::kHost);
  Array<T, 1> b = Vector<T>(c.b, MemorySpace::kHost);
  Array<T, 1> x = Vector<T>(std::vector<double>(n, 0.0), MemorySpace::kHost);
  KrylovOptions<T> options;
  options.method = c.method;
  options.relative_tolerance = c.absolute > 0.0 ? 0.0 : 1e-12;
  options.absolute_tolerance = c.absolute;
  options.max_iterations = c.max_iterations;
  options.restart = c.restart;
  options.l = c.l;
  if (!c.left.empty()) {
    options.left = &left;
  }
  if (!c.right.empty()) {
    options.right = &right;
  }
  KrylovReport report;
  const Status status = SolveKrylov<T>(op, b.view(), x.view(), options, report);
  EXPECT_EQ(report.outcome, c.outcome);
  EXPECT_EQ(report.breakdown, c.breakdown);
  if (c.cycles >= 0) {
    EXPECT_EQ(report.cycles, c.cycles);
  }
  if (c.outcome == KrylovOutcome::kConverged) {
    EXPECT_TRUE(status.ok()) << status.message();
  } else {
    EXPECT_EQ(status.code(), ErrorCode::kNumerical) << status.message();
  }
  const std::vector<double> got = Fetch(x);
  for (double v : got) {
    ASSERT_TRUE(std::isfinite(v));
  }
  const internal_krylov_test::Residual res = ResidualOf(c.a, c.b, got);
  const auto r = static_cast<double>(res.r);
  if (r == 0.0) {
    EXPECT_EQ(report.residual_norm, 0.0);
  } else {
    EXPECT_NEAR(report.residual_norm, r, 1e-5 * r);
  }
  // The outcome against theta, computed here from the tolerances: only a
  // converged solve has its residual within it.
  const long double theta = internal_krylov_test::Threshold(
      c.b, options.relative_tolerance, options.absolute_tolerance);
  if (c.outcome == KrylovOutcome::kConverged) {
    EXPECT_LE(
        res.r,
        (theta * (1.0L + (static_cast<long double>(n) * 0x1p-52L))) +
            (5.0L *
             static_cast<long double>(internal_krylov_test::UnitRoundoff<T>()) *
             res.s));
  } else {
    EXPECT_GT(res.r, theta);
  }
  if (!c.iterate.empty()) {
    if (c.close) {
      long double ee = 0.0L;
      long double xx = 0.0L;
      for (std::size_t i = 0; i < n; ++i) {
        const long double d = static_cast<long double>(got[i]) - c.iterate[i];
        ee += d * d;
        xx += static_cast<long double>(c.iterate[i]) * c.iterate[i];
      }
      EXPECT_LE(std::sqrt(ee), 1e-5L * std::sqrt(xx));
    } else {
      EXPECT_EQ(got, c.iterate);
    }
  }
}

std::vector<double> Zero(std::size_t n) { return std::vector<double>(n, 0.0); }

TYPED_TEST(KrylovBreakdowns, SymmetricMethods) {
  using T = TypeParam;
  const Sparse identity = Dense({{1, 0}, {0, 1}});
  const Sparse zero = Dense({{0, 0}, {0, 0}});
  std::vector<Case> cases;
  cases.push_back(MakeCase(
      "p^T A p = 0", KrylovMethod::kPcg, Dense({{1, 0}, {0, -1}}), {1, 1}, {},
      {}, KrylovOutcome::kBreakdown, KrylovBreakdown::kNotPositiveDefinite));
  for (bool on_left : {true, false}) {
    const std::vector<double> m1{1, -1};
    const std::vector<double> m2{1, -2};
    cases.push_back(MakeCase(
        "r^T M r = 0", KrylovMethod::kPcg, identity, {1, 1},
        on_left ? m1 : std::vector<double>{},
        on_left ? std::vector<double>{} : m1, KrylovOutcome::kBreakdown,
        KrylovBreakdown::kPreconditionerNotPositiveDefinite));
    for (KrylovMethod m : {KrylovMethod::kMinres, KrylovMethod::kSymmlq}) {
      cases.push_back(MakeCase(
          "r^T M r < 0", m, identity, {1, 1},
          on_left ? m2 : std::vector<double>{},
          on_left ? std::vector<double>{} : m2, KrylovOutcome::kBreakdown,
          KrylovBreakdown::kPreconditionerNotPositiveDefinite));
    }
  }
  for (KrylovMethod m : {KrylovMethod::kMinres, KrylovMethod::kSymmlq,
                         KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres}) {
    cases.push_back(MakeCase("zero matrix", m, zero, {1, 0}, {}, {},
                             KrylovOutcome::kBreakdown,
                             KrylovBreakdown::kSingular));
  }
  // Each breaks down before x changes (derived by hand): PCG at its first
  // p^T A p or at r^T M r of the start, MINRES and SYMMLQ at beta_1^2 < 0
  // of the start, and on the zero matrix at the first step, whose
  // correction is 0 (gamma_1 = 0, T_1 = 0, h_11 = 0).
  for (Case& c : cases) {
    c.iterate = Zero(c.b.size());
    Run<T>(c);
  }
}

TYPED_TEST(KrylovBreakdowns, NonsymmetricMethods) {
  using T = TypeParam;
  const Sparse identity = Dense({{1, 0}, {0, 1}});
  const Sparse swap = Dense({{0, 1}, {1, 0}});
  std::vector<Case> cases;
  for (KrylovMethod m : AllMethods()) {
    if (IsSymmetricMethod(m)) {
      continue;
    }
    cases.push_back(MakeCase("M_L r0 = 0", m, identity, {1, 1}, {0, 0}, {},
                             KrylovOutcome::kBreakdown,
                             KrylovBreakdown::kSingular));
    cases.back().iterate = Zero(2);  // before any step
    if (m != KrylovMethod::kGmres && m != KrylovMethod::kFlexibleGmres) {
      cases.push_back(MakeCase("first pivot", m, swap, {1, 0}, {}, {},
                               KrylovOutcome::kBreakdown,
                               KrylovBreakdown::kPivot));
      cases.back().iterate = Zero(2);  // at the first step, before y moves
    }
  }
  // The cases of tests/references/breakdown_cases.py.
  const Sparse two = Dense({{-2, -2}, {-2, -2}});
  cases.push_back(MakeCase("later pivot", KrylovMethod::kBicgstab, two, {-2, 0},
                           {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kPivot));
  cases.back().iterate = {1, -0.5};
  cases.push_back(MakeCase("later pivot", KrylovMethod::kCgs, two, {-2, 0}, {},
                           {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kPivot));
  cases.back().iterate = {1, -1};
  cases.push_back(MakeCase("later pivot", KrylovMethod::kTfqmr, two, {-2, 0},
                           {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kPivot));
  cases.back().iterate = {2.0 / 3.0, -1.0 / 3.0};
  cases.back().close = true;  // TFQMR: square roots
  cases.push_back(MakeCase("later pivot", KrylovMethod::kBicgstabL,
                           Dense({{-2, 0, 2}, {2, 0, -2}, {-1, -2, -1}}),
                           {1, 0, 0}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kPivot));
  cases.back().iterate = {-0.75, 0.625, -0.5};
  cases.push_back(MakeCase("rhat^T r = 0", KrylovMethod::kBicgstab,
                           Dense({{1, 2, 0}, {2, 1, 2}, {1, -2, 1}}),
                           {0, -1, 0}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kBiorthogonality));
  cases.back().iterate = {2, -1, -2};
  const Sparse upper = Dense({{-2, -2}, {0, -1}});
  cases.push_back(MakeCase("rhat^T r = 0", KrylovMethod::kCgs, upper, {-1, -2},
                           {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kBiorthogonality));
  cases.back().iterate = {-0.5, 1.5};
  cases.push_back(MakeCase("rhat^T r = 0", KrylovMethod::kTfqmr, upper,
                           {-1, -2}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kBiorthogonality));
  cases.back().iterate = {-0.25, 7.0 / 6.0};
  cases.back().close = true;  // TFQMR: square roots
  cases.push_back(MakeCase("rhat^T r = 0", KrylovMethod::kBicgstabL,
                           Dense({{-1, -2, 2}, {-1, -2, 2}, {-1, 2, 2}}),
                           {1, 0, 0}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kBiorthogonality));
  cases.back().iterate = {-1, -0.125, -0.375};
  cases.push_back(MakeCase(
      "t^T s = 0", KrylovMethod::kBicgstab, Dense({{-2, -2}, {-2, 0}}), {-2, 0},
      {}, {}, KrylovOutcome::kBreakdown, KrylovBreakdown::kStabilisation));
  cases.back().iterate = {1, 0};
  cases.push_back(MakeCase("sigma_j = 0", KrylovMethod::kBicgstabL,
                           Dense({{0, -1, 1}, {0, 1, -1}, {1, 2, -2}}),
                           {0, 2, -2}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kStabilisation));
  cases.back().iterate = {-4, 6, 6};
  cases.push_back(MakeCase("omega = 0", KrylovMethod::kBicgstabL,
                           Dense({{1, -1, -2}, {2, 0, -2}, {2, -1, -1}}),
                           {-1, -1, 0}, {}, {}, KrylovOutcome::kBreakdown,
                           KrylovBreakdown::kStabilisation));
  cases.back().iterate = {1, 1, 1};
  // A breakdown after which the true residual sqrt(1/8) meets the
  // threshold 3/8: convergence.
  Case judged = MakeCase("breakdown, then converged", KrylovMethod::kBicgstab,
                         Dense({{-2, 2, 1}, {2, 2, 0}, {0, -2, 2}}), {0, 0, -1},
                         {4, 4, 0.5}, {}, KrylovOutcome::kConverged,
                         KrylovBreakdown::kNone);
  judged.absolute = 0.375;
  // The iterate of the script; its residual b - A x = (1/4, 1/4, 0) has
  // the squared norm 1/8 exactly (computed below from the literal).
  judged.iterate = {-0.125, 0.0, -0.5};
  {
    const std::vector<double> rx = {0.0 - ((-2 * -0.125) + (2 * 0.0) - 0.5),
                                    0.0 - ((2 * -0.125) + (2 * 0.0)),
                                    -1.0 - ((-2 * 0.0) + (2 * -0.5))};
    EXPECT_EQ((rx[0] * rx[0]) + (rx[1] * rx[1]) + (rx[2] * rx[2]), 0.125);
  }
  cases.push_back(judged);
  for (const Case& c : cases) {
    Run<T>(c);
  }
}

TYPED_TEST(KrylovBreakdowns, BreakdownIsJudgedOnTheTrueResidual) {
  using T = TypeParam;
  // The same case with a threshold below sqrt(1/8): a breakdown.
  Case c = MakeCase("breakdown, not converged", KrylovMethod::kBicgstab,
                    Dense({{-2, 2, 1}, {2, 2, 0}, {0, -2, 2}}), {0, 0, -1},
                    {4, 4, 0.5}, {}, KrylovOutcome::kBreakdown,
                    KrylovBreakdown::kBiorthogonality);
  c.absolute = 0.25;
  c.iterate = {-0.125, 0.0, -0.5};  // the same last iterate
  Run<T>(c);
}

// A breakdown at the start of a later cycle keeps the iterate of the
// earlier ones: A = I, b = (1, 1), M_L = diag(1, 0). The first cycle solves
// the preconditioned system M_L x = M_L b exactly, x = (1, 0) (one step of
// each method on B = diag(1, 0) and M_L r_0 = (1, 0), derived by hand), with
// true residual (0, 1) of norm 1 < sqrt(2); the second starts from
// M_L r = 0: kSingular, and x stays (1, 0) (a stale correction would give
// (2, 0)). BiCGSTAB(2) breaks down in its first cycle instead, at the
// pivot u_2^T rhat = 0 of its second BiCG step (u_1 = r_1 = B r_0 = 0),
// also with x = (1, 0).
TYPED_TEST(KrylovBreakdowns, LaterCycleBreakdownKeepsTheIterate) {
  using T = TypeParam;
  const Sparse identity = Dense({{1, 0}, {0, 1}});
  for (KrylovMethod m : {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres,
                         KrylovMethod::kBicgstab, KrylovMethod::kCgs,
                         KrylovMethod::kTfqmr, KrylovMethod::kBicgstabL}) {
    const bool l = m == KrylovMethod::kBicgstabL;
    Case c = MakeCase("second cycle", m, identity, {1, 1}, {1, 0}, {},
                      KrylovOutcome::kBreakdown,
                      l ? KrylovBreakdown::kPivot : KrylovBreakdown::kSingular);
    c.iterate = {1, 0};
    c.cycles = l ? 1 : 2;  // BiCGSTAB(2) fails in its first cycle
    Run<T>(c);
  }
}

// An operator that applies `inner` for its first `good` calls and writes
// NaN afterwards.
template <class T>
struct Poisoned {
  const LinearOperator<T>* inner;
  std::int64_t good;
  std::int64_t* calls;
  Status operator()(Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    const std::int64_t k = (*calls)++;
    if (k < good) {
      return inner->Apply(trans, T{1}, x, T{0}, y);
    }
    for (index_t i = 0; i < y.extent(0); ++i) {
      y(i) = std::numeric_limits<T>::quiet_NaN();
    }
    return Status::Ok();
  }
};

TYPED_TEST(KrylovBreakdowns, NotFinite) {
  using T = TypeParam;
  constexpr index_t kOrder = 16;
  const Sparse spd = Problem(Kind::kSpd, kOrder);
  const SparseOperator<T> inner = OperatorOf<T>(spd, MemorySpace::kHost);
  const std::vector<double> b = RightHandSide(spd, Solution(kOrder));
  for (std::int64_t good : {1, 0}) {
    for (KrylovMethod method : AllMethods()) {
      SCOPED_TRACE(MethodName(method) + " good " + std::to_string(good));
      std::int64_t calls = 0;
      auto poisoned =
          MakeCallbackOperator<T>(kOrder, kOrder, MemorySpace::kHost,
                                  Poisoned<T>{&inner, good, &calls});
      ASSERT_TRUE(poisoned.ok());
      Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
      Array<T, 1> x =
          Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
      KrylovOptions<T> options;
      options.method = method;
      KrylovReport report;
      const Status status =
          SolveKrylov<T>(*poisoned, bv.view(), x.view(), options, report);
      EXPECT_EQ(status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(report.outcome, KrylovOutcome::kBreakdown);
      EXPECT_EQ(report.breakdown, KrylovBreakdown::kNotFinite);
      // good = 0: the initial true residual is not finite and no cycle
      // starts; good = 1: the first application inside the cycle.
      EXPECT_EQ(report.cycles, good);
      // No correction is formed from a non-finite scalar: x stays 0, and
      // its true residual, applied by the same operator, is not finite
      // (KrylovReport::residual_norm is that norm).
      EXPECT_EQ(Fetch(x), std::vector<double>(kOrder, 0.0));
      EXPECT_FALSE(std::isfinite(report.residual_norm));
    }
  }
}

TYPED_TEST(KrylovBreakdowns, IterationLimit) {
  using T = TypeParam;
  constexpr index_t kOrder = 64;
  for (KrylovMethod method : AllMethods()) {
    const Kind kind =
        IsSymmetricMethod(method) ? Kind::kSpd : Kind::kNonsymmetric;
    const Sparse a = Problem(kind, kOrder);
    const std::vector<double> b = RightHandSide(a, Solution(kOrder));
    for (std::int64_t limit : {1, 0}) {
      SCOPED_TRACE(MethodName(method) + " limit " + std::to_string(limit));
      Case c = MakeCase("limit", method, a, b, {}, {},
                        KrylovOutcome::kIterationLimit, KrylovBreakdown::kNone);
      c.max_iterations = limit;
      Run<T>(c);
      const SparseOperator<T> op = OperatorOf<T>(a, MemorySpace::kHost);
      Array<T, 1> bv = Vector<T>(b, MemorySpace::kHost);
      Array<T, 1> x =
          Vector<T>(std::vector<double>(kOrder, 0.0), MemorySpace::kHost);
      KrylovOptions<T> options;
      options.method = method;
      options.max_iterations = limit;
      KrylovReport report;
      ASSERT_FALSE(
          SolveKrylov<T>(op, bv.view(), x.view(), options, report).ok());
      EXPECT_EQ(report.iterations, limit);
      EXPECT_EQ(report.cycles, limit);
      if (limit == 0) {
        EXPECT_EQ(Fetch(x), std::vector<double>(kOrder, 0.0));
      }
    }
  }
}

// One iteration on A = diag(1, 3), b = (1, 1), from x = 0, derived by hand
// (exact rationals; no cycle meets theta = 1e-12 ||b||):
// - PCG: alpha = b.b / b.Ab = 2/4, x = (1/2, 1/2);
// - MINRES, GMRES and flexible GMRES: the minimal residual over span{b},
//   x = (b.Ab / Ab.Ab) b = (4/10) b = (2/5, 2/5);
// - SYMMLQ (the SYMMLQ point at the limit): x = t A b with
//   b - A x orthogonal to b, t = b.b / b.A^2 b = 2/10, x = (1/5, 3/5);
// - BiCGSTAB and BiCGSTAB(1): alpha = 1/2, s = (1/2, -1/2), t = A s =
//   (1/2, -3/2), omega = t.s / t.t = 2/5, x = alpha b + omega s =
//   (7/10, 3/10);
// - CGS: alpha = 1/2, q = b - alpha A b = (1/2, -1/2), x = alpha (b + q) =
//   (3/4, 1/4);
// - TFQMR (one half step): alpha = 1/2, w = (1/2, -1/2), theta = |w| /
//   |b| = 1/2, c^2 = 1 / (1 + theta^2) = 4/5, eta = c^2 alpha = 2/5,
//   x = eta b = (2/5, 2/5).
// The dyadic ones (PCG, CGS) are compared exactly, the others within
// 1e-5 relative.
TYPED_TEST(KrylovBreakdowns, IterationLimitAfterOneIteration) {
  using T = TypeParam;
  struct One {
    KrylovMethod method;
    std::vector<double> x;
    bool close;
  };
  const std::vector<One> ones{{KrylovMethod::kPcg, {0.5, 0.5}, false},
                              {KrylovMethod::kMinres, {0.4, 0.4}, true},
                              {KrylovMethod::kSymmlq, {0.2, 0.6}, true},
                              {KrylovMethod::kGmres, {0.4, 0.4}, true},
                              {KrylovMethod::kFlexibleGmres, {0.4, 0.4}, true},
                              {KrylovMethod::kBicgstab, {0.7, 0.3}, true},
                              {KrylovMethod::kBicgstabL, {0.7, 0.3}, true},
                              {KrylovMethod::kCgs, {0.75, 0.25}, false},
                              {KrylovMethod::kTfqmr, {0.4, 0.4}, true}};
  for (const One& one : ones) {
    Case c = MakeCase("one iteration", one.method, Dense({{1, 0}, {0, 3}}),
                      {1, 1}, {}, {}, KrylovOutcome::kIterationLimit,
                      KrylovBreakdown::kNone);
    c.max_iterations = 1;
    c.l = 1;
    c.iterate = one.x;
    c.close = one.close;
    c.cycles = 1;
    Run<T>(c);
  }
}

TYPED_TEST(KrylovBreakdowns, Stagnation) {
  using T = TypeParam;
  for (KrylovMethod method :
       {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres}) {
    Case c = MakeCase("rotation", method, Dense({{0, 1}, {-1, 0}}), {1, 0}, {},
                      {}, KrylovOutcome::kStagnation, KrylovBreakdown::kNone);
    c.restart = 1;
    // The one Arnoldi step gives h_11 = 0 and y = g_1 / h_21-rotated = 0:
    // the correction is 0 and x stays 0 (derived by hand).
    c.iterate = Zero(2);
    Run<T>(c);
  }
}

}  // namespace
}  // namespace imce
