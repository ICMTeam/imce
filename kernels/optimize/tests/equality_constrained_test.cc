// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeAugmentedLagrangian() (equality_constrained.h) and
// MinimizeSqp() (sqp.h). Expected values: KKT points derived by hand,
// (1/2, 1/2) with lambda = -1 for x^2 + y^2 on x + y = 1 and (-1, -1) with
// lambda = 1/2 for x + y on x^2 + y^2 = 2 (each objective shifted so that
// its minimum is 0, optimize.h); the KKT residual and the violation are
// evaluated by the tests at the returned (x, lambda).
#include "imce/kernels/optimize/equality_constrained.h"

#include <gtest/gtest.h>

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
    const Vec v = Values(x);
    value = p.f(v);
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
      return Status(ErrorCode::kOverflow, "the constraints failed");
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
      return Status(ErrorCode::kIo, "the jacobian failed");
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

TEST(EqualityConstrained, CallbackFailuresKeepTheLastAcceptedIterate) {
  // A failure of the constraints (at calls 1, half and the last) or of the
  // Jacobian (the same) returns its Status with x and lambda as a run
  // limited to the iterations the failed run completed leaves them.
  for (const bool sqp : {false, true}) {
    Problem whole = Circle();
    const Outcome full = sqp ? Sqp(whole, {-1.5, -0.5}, {1.0})
                             : Augmented(whole, {-1.5, -0.5}, {0.0});
    ASSERT_TRUE(full.status.ok());
    ASSERT_GE(whole.constraint_calls, 4);
    ASSERT_GE(whole.jacobian_calls, 3);
    for (const bool jacobian : {false, true}) {
      const std::int64_t calls =
          jacobian ? whole.jacobian_calls : whole.constraint_calls;
      for (const std::int64_t fail_at : {std::int64_t{1}, calls / 2, calls}) {
        Problem p = Circle();
        (jacobian ? p.fail_jacobian_at : p.fail_constraint_at) = fail_at;
        const Outcome out = sqp ? Sqp(p, {-1.5, -0.5}, {1.0})
                                : Augmented(p, {-1.5, -0.5}, {0.0});
        const std::string where = std::string(sqp ? "sqp" : "augmented") +
                                  (jacobian ? " jacobian " : " constraints ") +
                                  std::to_string(fail_at);
        EXPECT_EQ(out.status.code(),
                  jacobian ? ErrorCode::kIo : ErrorCode::kOverflow)
            << where;
        EXPECT_EQ(out.status.message(),
                  jacobian ? "the jacobian failed" : "the constraints failed")
            << where;
        EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure)
            << where;
        Problem q = Circle();
        AugmentedLagrangianOptions al;
        al.criteria.max_iterations = out.report.iterations;
        SqpOptions so;
        so.criteria.max_iterations = out.report.iterations;
        const Outcome prefix = sqp ? Sqp(q, {-1.5, -0.5}, {1.0}, so)
                                   : Augmented(q, {-1.5, -0.5}, {0.0}, al);
        EXPECT_TRUE(SameBits(out.x, prefix.x)) << where;
        EXPECT_TRUE(SameBits(out.lambda, prefix.lambda)) << where;
      }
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
