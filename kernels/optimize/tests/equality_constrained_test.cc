// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeAugmentedLagrangian() (equality_constrained.h) and
// MinimizeSqp() (sqp.h). Expected values: KKT points derived by hand,
// (1/2, 1/2) with lambda = -1 for x^2 + y^2 on x + y = 1 and (-1, -1) with
// lambda = 1/2 for x + y on x^2 + y^2 = 2 (each objective shifted so that
// its minimum is 0, optimize.h); the KKT residual and the violation are
// evaluated by the tests at the returned (x, lambda).
#include "imce/kernels/optimize/equality_constrained.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/optimize/optimize.h"
#include "imce/kernels/optimize/sqp.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::HostVector;
using optimize_test::MakeVector;
using optimize_test::Matrix;
using optimize_test::MaxDifference;
using optimize_test::MaxNorm;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;

using Vec = std::vector<double>;
using Rows = std::vector<std::vector<double>>;

// A problem given by formulas, with call counters and an optional failure
// of the constraint function.
struct Problem {
  std::int64_t p = 0;
  std::function<double(const Vec&)> f;
  std::function<Vec(const Vec&)> g;
  std::function<Vec(const Vec&)> c;
  std::function<Rows(const Vec&)> a;
  std::function<Rows(const Vec&, const Vec&)> w;  // the Lagrangian Hessian
  std::int64_t objective_calls = 0;
  std::int64_t constraint_calls = 0;
  std::int64_t jacobian_calls = 0;
  std::int64_t hessian_calls = 0;
  std::int64_t fail_constraint_at = -1;
  std::int64_t nan_constraint_at = -1;
  std::int64_t fail_jacobian_at = -1;
  std::int64_t fail_objective_at = -1;
  std::int64_t fail_hessian_at = -1;
  std::int64_t shift_objective_at = -1;  // returns f - 100 at that call

  // ||grad f + A^T lambda||_inf and ||c||_inf, evaluated by the test.
  [[nodiscard]] double Stationarity(const Vec& x, const Vec& lambda) const {
    Vec r = g(x);
    const Rows av = a(x);
    for (std::size_t j = 0; j < x.size(); ++j) {
      for (std::size_t i = 0; i < lambda.size(); ++i) {
        r[j] += av[i][j] * lambda[i];
      }
    }
    return MaxNorm(r);
  }
};

struct Outcome {
  Status status;
  OptimizeReport report;
  Vec x;
  Vec lambda;
};

auto Objective(Problem& p) {
  return [&p](const Vector& x, double& value, const Vector& gradient) {
    ++p.objective_calls;
    if (p.objective_calls == p.fail_objective_at) {
      return optimize_test::CallbackError(ErrorCode::kAllocation,
                                          "the objective failed");
    }
    const Vec v = Values(x);
    value = p.f(v);
    if (p.objective_calls == p.shift_objective_at) {
      value -= 100.0;
    }
    const Vec gv = p.g(v);
    for (std::size_t i = 0; i < gv.size(); ++i) {
      gradient(static_cast<index_t>(i)) = gv[i];
    }
    return Status::Ok();
  };
}

auto Constraints(Problem& p) {
  return [&p](const Vector& x, const Vector& value) {
    ++p.constraint_calls;
    if (p.constraint_calls == p.fail_constraint_at) {
      return optimize_test::CallbackError(ErrorCode::kOverflow,
                                          "the constraints failed");
    }
    Vec cv = p.c(Values(x));
    if (p.constraint_calls == p.nan_constraint_at) {
      cv[0] = std::nan("");
    }
    for (std::size_t i = 0; i < cv.size(); ++i) {
      value(static_cast<index_t>(i)) = cv[i];
    }
    return Status::Ok();
  };
}

void Fill(const Rows& rows, const Matrix& m) {
  for (std::size_t i = 0; i < rows.size(); ++i) {
    for (std::size_t j = 0; j < rows[i].size(); ++j) {
      m(static_cast<index_t>(i), static_cast<index_t>(j)) = rows[i][j];
    }
  }
}

auto Jacobian(Problem& p) {
  return [&p](const Vector& x, const Matrix& m) {
    ++p.jacobian_calls;
    if (p.jacobian_calls == p.fail_jacobian_at) {
      return optimize_test::CallbackError(ErrorCode::kIo,
                                          "the jacobian failed");
    }
    Fill(p.a(Values(x)), m);
    return Status::Ok();
  };
}

Outcome Augmented(
    Problem& p, const Vec& x0, const Vec& lambda0,
    const AugmentedLagrangianOptions& options = AugmentedLagrangianOptions()) {
  HostVector x = MakeVector(x0);
  HostVector lambda = MakeVector(lambda0);
  Outcome out;
  out.status = MinimizeAugmentedLagrangian(Objective(p), Constraints(p),
                                           Jacobian(p), p.p, x.view(),
                                           lambda.view(), options, out.report);
  out.x = Values(x.view());
  out.lambda = Values(lambda.view());
  return out;
}

Outcome Sqp(Problem& p, const Vec& x0, const Vec& lambda0,
            const SqpOptions& options = SqpOptions()) {
  HostVector x = MakeVector(x0);
  HostVector lambda = MakeVector(lambda0);
  Outcome out;
  out.status = MinimizeSqp(
      Objective(p), Constraints(p), Jacobian(p),
      [&p](const Vector& point, const Vector& multipliers, const Matrix& m) {
        ++p.hessian_calls;
        if (p.hessian_calls == p.fail_hessian_at) {
          return optimize_test::CallbackError(ErrorCode::kVersion,
                                              "the hessian failed");
        }
        Fill(p.w(Values(point), Values(multipliers)), m);
        return Status::Ok();
      },
      p.p, x.view(), lambda.view(), options, out.report);
  out.x = Values(x.view());
  out.lambda = Values(lambda.view());
  return out;
}

// x^2 + y^2 - 1/2 on x + y = 1: (1/2, 1/2), lambda = -1, minimum 0.
Problem Linear() {
  Problem p;
  p.p = 1;
  p.f = [](const Vec& x) { return (x[0] * x[0]) + (x[1] * x[1]) - 0.5; };
  p.g = [](const Vec& x) { return Vec{2.0 * x[0], 2.0 * x[1]}; };
  p.c = [](const Vec& x) { return Vec{x[0] + x[1] - 1.0}; };
  p.a = [](const Vec&) { return Rows{{1.0, 1.0}}; };
  p.w = [](const Vec&, const Vec&) { return Rows{{2.0, 0.0}, {0.0, 2.0}}; };
  return p;
}

// x + y + 2 on x^2 + y^2 = 2: (-1, -1), lambda = 1/2, minimum 0.
Problem Circle() {
  Problem p;
  p.p = 1;
  p.f = [](const Vec& x) { return x[0] + x[1] + 2.0; };
  p.g = [](const Vec&) { return Vec{1.0, 1.0}; };
  p.c = [](const Vec& x) { return Vec{(x[0] * x[0]) + (x[1] * x[1]) - 2.0}; };
  p.a = [](const Vec& x) { return Rows{{2.0 * x[0], 2.0 * x[1]}}; };
  p.w = [](const Vec&, const Vec& l) {
    return Rows{{2.0 * l[0], 0.0}, {0.0, 2.0 * l[0]}};
  };
  return p;
}

// x^2 on x = 1 and x = -1: inconsistent.
Problem Inconsistent() {
  Problem p;
  p.p = 2;
  p.f = [](const Vec& x) { return x[0] * x[0]; };
  p.g = [](const Vec& x) { return Vec{2.0 * x[0]}; };
  p.c = [](const Vec& x) { return Vec{x[0] - 1.0, x[0] + 1.0}; };
  p.a = [](const Vec&) { return Rows{{1.0}, {1.0}}; };
  p.w = [](const Vec&, const Vec&) { return Rows{{2.0}}; };
  return p;
}

// The claim's distance bound: with stationarity and violation both at most
// 1e-8, these well-conditioned KKT systems put (x, lambda) within 1e-7 of
// the KKT point (the inverse KKT matrices have norms below 3).
constexpr double kTolerance = 1e-8;
constexpr double kDistance = 1e-7;

void ExpectKktPoint(const Problem& p, const Outcome& out, const Vec& x_star,
                    const Vec& lambda_star) {
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kConverged);
  const double stationarity = p.Stationarity(out.x, out.lambda);
  const double violation = MaxNorm(p.c(out.x));
  EXPECT_LE(stationarity, kTolerance);
  EXPECT_LE(violation, kTolerance);
  EXPECT_TRUE(SameBits(out.report.optimality, stationarity));
  EXPECT_TRUE(SameBits(out.report.constraint_violation, violation));
  EXPECT_LE(MaxDifference(out.x, x_star), kDistance);
  EXPECT_LE(MaxDifference(out.lambda, lambda_star), kDistance);
  EXPECT_EQ(out.report.objective_evaluations, p.objective_calls);
  EXPECT_EQ(out.report.constraint_evaluations, p.constraint_calls);
  EXPECT_EQ(out.report.constraint_jacobian_evaluations, p.jacobian_calls);
  EXPECT_EQ(out.report.derivative_evaluations, p.hessian_calls);
}

TEST(EqualityConstrained, AugmentedLagrangianFindsTheKktPoints) {
  Problem linear = Linear();
  ExpectKktPoint(linear, Augmented(linear, {0.0, 0.0}, {0.0}), {0.5, 0.5},
                 {-1.0});
  Problem circle = Circle();
  ExpectKktPoint(circle, Augmented(circle, {-1.5, -0.5}, {0.0}), {-1.0, -1.0},
                 {0.5});
}

TEST(EqualityConstrained, SqpFindsTheKktPoints) {
  Problem linear = Linear();
  const Outcome one = Sqp(linear, {0.0, 0.0}, {0.0});
  ExpectKktPoint(linear, one, {0.5, 0.5}, {-1.0});
  // A quadratic objective with a linear constraint: the first KKT step is
  // exact (up to rounding) and the full step is accepted.
  EXPECT_EQ(one.report.iterations, 1);
  EXPECT_LE(MaxDifference(one.x, {0.5, 0.5}), 1e-15);
  EXPECT_LE(MaxDifference(one.lambda, {-1.0}), 1e-15);
  Problem circle = Circle();
  ExpectKktPoint(circle, Sqp(circle, {-1.5, -0.5}, {1.0}), {-1.0, -1.0}, {0.5});
}

// Every accepted SQP step, from runs limited to k = 1, 2, ... iterations:
// with nu_k the merit weight the k-th iteration used (the reported
// penalty of the run limited to k iterations), the merit function
// phi = f + nu_k ||c||_1 evaluated by the test does not increase from
// x_{k-1} to x_k (beyond 2^-50 |phi| for the rounding of the test's sums;
// the backtracking condition with c_1 alpha D < 0 is stricter).
TEST(EqualityConstrained, EverySqpStepDecreasesTheMerit) {
  Problem whole = Circle();
  const Outcome full = Sqp(whole, {-1.5, -0.5}, {1.0});
  ASSERT_TRUE(full.status.ok());
  ASSERT_GE(full.report.iterations, 3);
  Vec x = {-1.5, -0.5};
  for (std::int64_t k = 1; k <= full.report.iterations; ++k) {
    Problem p = Circle();
    SqpOptions options;
    options.criteria.max_iterations = k;
    const Outcome next = Sqp(p, {-1.5, -0.5}, {1.0}, options);
    const double nu = next.report.penalty;
    ASSERT_TRUE(std::isfinite(nu));
    const auto merit = [&p, nu](const Vec& point) {
      double norm = 0.0;
      for (const double v : p.c(point)) {
        norm += std::fabs(v);
      }
      return p.f(point) + (nu * norm);
    };
    const double before = merit(x);
    EXPECT_LE(merit(next.x), before + (0x1p-50 * std::fabs(before))) << k;
    x = next.x;
  }
  EXPECT_TRUE(SameBits(x, full.x));
}

TEST(EqualityConstrained, InconsistentConstraintsEndByName) {
  AugmentedLagrangianOptions options;
  options.max_penalty = 1e6;
  Problem p = Inconsistent();
  const Outcome al = Augmented(p, {0.5}, {0.0, 0.0}, options);
  EXPECT_EQ(al.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(al.report.outcome, OptimizeOutcome::kPenaltyLimit);
  EXPECT_GT(al.report.penalty, 1e6);
  EXPECT_TRUE(std::isfinite(al.x[0]));
  // The KKT matrix [[2, 1, 1], [1, 0, 0], [1, 0, 0]] is singular.
  Problem q = Inconsistent();
  const Outcome sqp = Sqp(q, {0.5}, {0.0, 0.0});
  EXPECT_EQ(sqp.report.outcome, OptimizeOutcome::kLinearSolveFailure);
  EXPECT_EQ(sqp.x, (Vec{0.5}));
  EXPECT_EQ(sqp.lambda, (Vec{0.0, 0.0}));
}

// The callbacks of the equality-constrained minimisers, as rows of the
// claim's failure table (positions first, middle, last of each).
enum class Callback : std::uint8_t {
  kObjective,
  kConstraints,
  kJacobian,
  kHessian
};

struct FailureRow {
  bool sqp;
  Callback callback;
};

const std::vector<FailureRow>& FailureRows() {
  static const std::vector<FailureRow> rows = {
      {false, Callback::kObjective},  {false, Callback::kConstraints},
      {false, Callback::kJacobian},   {true, Callback::kObjective},
      {true, Callback::kConstraints}, {true, Callback::kJacobian},
      {true, Callback::kHessian}};
  return rows;
}

std::int64_t& FailAt(Problem& p, Callback callback) {
  switch (callback) {
    case Callback::kObjective:
      return p.fail_objective_at;
    case Callback::kConstraints:
      return p.fail_constraint_at;
    case Callback::kJacobian:
      return p.fail_jacobian_at;
    case Callback::kHessian:
      break;
  }
  return p.fail_hessian_at;
}

std::int64_t Calls(const Problem& p, Callback callback) {
  switch (callback) {
    case Callback::kObjective:
      return p.objective_calls;
    case Callback::kConstraints:
      return p.constraint_calls;
    case Callback::kJacobian:
      return p.jacobian_calls;
    case Callback::kHessian:
      break;
  }
  return p.hessian_calls;
}

Status Expected(Callback callback) {
  switch (callback) {
    case Callback::kObjective:
      return optimize_test::CallbackError(ErrorCode::kAllocation,
                                          "the objective failed");
    case Callback::kConstraints:
      return optimize_test::CallbackError(ErrorCode::kOverflow,
                                          "the constraints failed");
    case Callback::kJacobian:
      return optimize_test::CallbackError(ErrorCode::kIo,
                                          "the jacobian failed");
    case Callback::kHessian:
      break;
  }
  return optimize_test::CallbackError(ErrorCode::kVersion,
                                      "the hessian failed");
}

TEST(EqualityConstrained, CallbackFailuresKeepTheLastAcceptedIterate) {
  // Each row: a failure at the first, a middle and the last call returns
  // its Status unchanged with x and lambda at the last accepted (outer)
  // iterate. That iterate comes from runs limited to j iterations (their
  // calls of the failing function, iterates and multipliers), not from the
  // failing run; the report's objective is f there as the test evaluates
  // it (NaN only when the objective failed at its first call).
  const Vec x0 = {-1.5, -0.5};
  for (const FailureRow& row : FailureRows()) {
    const Vec lambda0 = {row.sqp ? 1.0 : 0.0};
    const auto run = [&](Problem& p, std::int64_t limit) {
      AugmentedLagrangianOptions al;
      al.criteria.max_iterations = limit;
      SqpOptions so;
      so.criteria.max_iterations = limit;
      return row.sqp ? Sqp(p, x0, lambda0, so) : Augmented(p, x0, lambda0, al);
    };
    Problem whole = Circle();
    const Outcome full = run(whole, 1000);
    ASSERT_TRUE(full.status.ok());
    ASSERT_GE(full.report.iterations, 2);
    const auto steps = optimize_test::AcceptedSteps(
        [&](std::int64_t j) {
          Problem q = Circle();
          const Outcome limited = run(q, j);
          return optimize_test::Accepted{Calls(q, row.callback), limited.x,
                                         limited.lambda};
        },
        full.report.iterations);
    const std::int64_t calls = Calls(whole, row.callback);
    ASSERT_GE(calls, 2);
    for (const std::int64_t fail_at : {std::int64_t{1}, calls / 2, calls}) {
      Problem p = Circle();
      FailAt(p, row.callback) = fail_at;
      const Outcome out = run(p, 1000);
      const std::string where = std::string(row.sqp ? "sqp " : "augmented ") +
                                std::to_string(static_cast<int>(row.callback)) +
                                " at " + std::to_string(fail_at);
      optimize_test::ExpectSameStatus(out.status, Expected(row.callback));
      EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure) << where;
      const std::int64_t j = optimize_test::CompletedBefore(steps, fail_at);
      EXPECT_EQ(out.report.iterations, std::max<std::int64_t>(j, 0)) << where;
      EXPECT_TRUE(SameBits(out.x, j < 0 ? x0 : steps[j].x)) << where;
      EXPECT_TRUE(SameBits(out.lambda, j < 0 ? lambda0 : steps[j].lambda))
          << where;
      if (row.callback == Callback::kObjective && fail_at == 1) {
        EXPECT_TRUE(std::isnan(out.report.objective)) << where;
      } else {
        EXPECT_TRUE(SameBits(out.report.objective, p.f(out.x))) << where;
      }
    }
  }
}

TEST(EqualityConstrained, TheLowerLimitAppliesToTheObjective) {
  // f = -1, c = x from x_0 = 0, lambda_0 = 0 with the limit 0: f(x_0) is
  // below it although x_0 is a KKT point: kUnboundedBelow at once, x
  // unchanged, objective -1.
  const auto constant = [](double value) {
    Problem p;
    p.p = 1;
    p.f = [value](const Vec&) { return value; };
    p.g = [](const Vec&) { return Vec{0.0}; };
    p.c = [](const Vec& x) { return Vec{x[0]}; };
    p.a = [](const Vec&) { return Rows{{1.0}}; };
    p.w = [](const Vec&, const Vec&) { return Rows{{0.0}}; };
    return p;
  };
  for (const bool sqp : {false, true}) {
    Problem p = constant(-1.0);
    AugmentedLagrangianOptions al;
    al.criteria.objective_lower_limit = 0.0;
    SqpOptions so;
    so.criteria.objective_lower_limit = 0.0;
    const Outcome out =
        sqp ? Sqp(p, {0.0}, {0.0}, so) : Augmented(p, {0.0}, {0.0}, al);
    EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kUnboundedBelow);
    EXPECT_EQ(out.x, (Vec{0.0}));
    EXPECT_EQ(out.report.objective, -1.0);
  }
  // f = 0, c = x from x_0 = 1, lambda_0 = -10, mu_0 = 10, limit -1: the
  // augmented Lagrangian L_A(1) = -10 + 5 = -5 is below the limit but f is
  // not: the augmented Lagrangian converges to the KKT point x = 0,
  // lambda = 0.
  Problem zero = constant(0.0);
  AugmentedLagrangianOptions al;
  al.criteria.objective_lower_limit = -1.0;
  const Outcome converged = Augmented(zero, {1.0}, {-10.0}, al);
  ASSERT_TRUE(converged.status.ok()) << converged.status.message();
  EXPECT_LE(std::fabs(converged.x[0]), kTolerance);
  EXPECT_LE(std::fabs(converged.lambda[0]), kTolerance);
  // f = -x, c = y from (0, 0), limit -100: f is unbounded below along the
  // constraint; an inner trial with f < -100 ends the augmented Lagrangian
  // with kUnboundedBelow, x and lambda at the last accepted outer iterate
  // (x_0 and lambda_0: no outer iteration completes).
  Problem line;
  line.p = 1;
  line.f = [](const Vec& x) { return -x[0]; };
  line.g = [](const Vec&) { return Vec{-1.0, 0.0}; };
  line.c = [](const Vec& x) { return Vec{x[1]}; };
  line.a = [](const Vec&) { return Rows{{0.0, 1.0}}; };
  line.w = [](const Vec&, const Vec&) { return Rows{{0.0, 0.0}, {0.0, 0.0}}; };
  AugmentedLagrangianOptions limited;
  limited.criteria.objective_lower_limit = -100.0;
  const Outcome below = Augmented(line, {0.0, 0.0}, {0.0}, limited);
  EXPECT_EQ(below.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(below.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(below.report.iterations, 0);
  EXPECT_EQ(below.x, (Vec{0.0, 0.0}));
  EXPECT_EQ(below.lambda, (Vec{0.0}));
  EXPECT_EQ(below.report.objective, 0.0);
  // f = -x, c = x from x_0 = 0, lambda_0 = 0, mu = 10, limit -1/2: the
  // first inner trial x = 1 (alpha_0 = 1 / |grad L_A| = 1) has f = -1
  // below the limit while L_A = -1 + 5 = 4 is not: kUnboundedBelow at
  // once, the outer state of x_0 kept.
  Problem tied;
  tied.p = 1;
  tied.f = [](const Vec& x) { return -x[0]; };
  tied.g = [](const Vec&) { return Vec{-1.0}; };
  tied.c = [](const Vec& x) { return Vec{x[0]}; };
  tied.a = [](const Vec&) { return Rows{{1.0}}; };
  tied.w = [](const Vec&, const Vec&) { return Rows{{0.0}}; };
  AugmentedLagrangianOptions half;
  half.criteria.objective_lower_limit = -0.5;
  const Outcome trial = Augmented(tied, {0.0}, {0.0}, half);
  EXPECT_EQ(trial.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(trial.report.iterations, 0);
  EXPECT_EQ(trial.x, (Vec{0.0}));
  EXPECT_EQ(trial.lambda, (Vec{0.0}));
  EXPECT_EQ(trial.report.objective, 0.0);
  // Three objective calls: x_0 for the outer state, x_0 again as the
  // start of the inner solve, the trial x = 1.
  EXPECT_EQ(tied.objective_calls, 3);
}

TEST(EqualityConstrained, TheAugmentedReEvaluationIsHeldToTheLimit) {
  // The last objective call of a converged run is the evaluation of the
  // last inner result. Returning f - 100 there (below the limit -50, while
  // every inner evaluation was above it) ends with kUnboundedBelow, x and
  // lambda at the previous outer iterate (a run limited to one iteration
  // fewer), and the multipliers not updated.
  const Vec x0 = {-1.5, -0.5};
  Problem whole = Circle();
  const Outcome full = Augmented(whole, x0, {0.0});
  ASSERT_TRUE(full.status.ok());
  ASSERT_GE(full.report.iterations, 1);
  AugmentedLagrangianOptions options;
  options.criteria.objective_lower_limit = -50.0;
  Problem p = Circle();
  p.shift_objective_at = whole.objective_calls;
  const Outcome out = Augmented(p, x0, {0.0}, options);
  EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(out.report.iterations, full.report.iterations - 1);
  options.criteria.max_iterations = full.report.iterations - 1;
  Problem q = Circle();
  const Outcome prefix = Augmented(q, x0, {0.0}, options);
  EXPECT_TRUE(SameBits(out.x, prefix.x));
  EXPECT_TRUE(SameBits(out.lambda, prefix.lambda));
  // The report keeps f of the previous outer iterate, as the test
  // evaluates it.
  EXPECT_TRUE(SameBits(out.report.objective, Circle().f(prefix.x)));
}

TEST(EqualityConstrained, TheRelativeToleranceSetsTheThreshold) {
  // tau_a = 0, tau_r = 1e-4 on the circle problem: theta = 1e-4 pi(x_0,
  // lambda_0) with pi evaluated by the test; the returned iterate has pi
  // <= theta and ||c||_inf <= tau_c = 1e-8, and every earlier one (runs
  // limited to j iterations, j < K) fails one of them.
  const Vec x0 = {-1.5, -0.5};
  for (const bool sqp : {false, true}) {
    const Vec lambda0 = {sqp ? 1.0 : 0.0};
    const Problem shape = Circle();
    const double theta = 1e-4 * shape.Stationarity(x0, lambda0);
    const auto run = [&](std::int64_t limit) {
      Problem p = Circle();
      AugmentedLagrangianOptions al;
      al.criteria.absolute_tolerance = 0.0;
      al.criteria.relative_tolerance = 1e-4;
      al.criteria.max_iterations = limit;
      SqpOptions so;
      so.criteria.absolute_tolerance = 0.0;
      so.criteria.relative_tolerance = 1e-4;
      so.criteria.max_iterations = limit;
      return sqp ? Sqp(p, x0, lambda0, so) : Augmented(p, x0, lambda0, al);
    };
    const Outcome out = run(1000);
    ASSERT_TRUE(out.status.ok()) << out.status.message();
    EXPECT_TRUE(SameBits(out.report.threshold, theta));
    ASSERT_GE(out.report.iterations, 1);
    EXPECT_LE(shape.Stationarity(out.x, out.lambda), theta);
    EXPECT_LE(MaxNorm(shape.c(out.x)), kTolerance);
    for (std::int64_t j = 0; j < out.report.iterations; ++j) {
      const Outcome before = run(j);
      EXPECT_EQ(before.report.outcome, OptimizeOutcome::kIterationLimit);
      EXPECT_TRUE(shape.Stationarity(before.x, before.lambda) > theta ||
                  MaxNorm(shape.c(before.x)) > kTolerance)
          << j;
    }
  }
}

TEST(EqualityConstrained, AugmentedNotFiniteAtTheInnerResultRestores) {
  // The last constraint call of a converged run is the evaluation at the
  // last inner result; NaN there ends with kNotFinite, x at the previous
  // outer iterate and lambda unchanged.
  Problem whole = Circle();
  const Outcome full = Augmented(whole, {-1.5, -0.5}, {0.0});
  ASSERT_TRUE(full.status.ok());
  Problem p = Circle();
  p.nan_constraint_at = whole.constraint_calls;
  const Outcome out = Augmented(p, {-1.5, -0.5}, {0.0});
  EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kNotFinite);
  EXPECT_EQ(out.report.iterations, full.report.iterations - 1);
  Problem q = Circle();
  AugmentedLagrangianOptions options;
  options.criteria.max_iterations = out.report.iterations;
  const Outcome prefix = Augmented(q, {-1.5, -0.5}, {0.0}, options);
  EXPECT_TRUE(SameBits(out.x, prefix.x));
  EXPECT_TRUE(SameBits(out.lambda, prefix.lambda));
  // The report keeps f of the previous outer iterate, as the test
  // evaluates it.
  EXPECT_TRUE(SameBits(out.report.objective, Circle().f(prefix.x)));
}

TEST(EqualityConstrained, NotFiniteStartsEndByName) {
  for (const bool sqp : {false, true}) {
    Problem p = Linear();
    const Outcome out = sqp ? Sqp(p, {0.0, 0.0}, {std::nan("")})
                            : Augmented(p, {0.0, 0.0}, {std::nan("")});
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kNotFinite);
    EXPECT_EQ(p.objective_calls + p.constraint_calls, 0);
    Problem q = Linear();
    q.c = [](const Vec&) { return Vec{INFINITY}; };
    const Outcome c =
        sqp ? Sqp(q, {0.0, 0.0}, {0.0}) : Augmented(q, {0.0, 0.0}, {0.0});
    EXPECT_EQ(c.report.outcome, OptimizeOutcome::kNotFinite);
    EXPECT_EQ(c.x, (Vec{0.0, 0.0}));
  }
}

TEST(EqualityConstrained, RunsAreDeterministic) {
  for (const bool sqp : {false, true}) {
    Problem a = Circle();
    Problem b = Circle();
    const Outcome first =
        sqp ? Sqp(a, {-1.5, -0.5}, {1.0}) : Augmented(a, {-1.5, -0.5}, {0.0});
    const Outcome second =
        sqp ? Sqp(b, {-1.5, -0.5}, {1.0}) : Augmented(b, {-1.5, -0.5}, {0.0});
    EXPECT_TRUE(SameBits(first.x, second.x));
    EXPECT_TRUE(SameBits(first.lambda, second.lambda));
    optimize_test::ExpectSameReport(first.report, second.report);
  }
}

}  // namespace
}  // namespace imce
