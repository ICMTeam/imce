// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeLeastSquares() (least_squares.h). Expected values: an
// exponential fit to exact data (zero residual) with its parameters, a
// problem with nonzero residual whose minimiser (0, 3) and minimum a^2/2 are
// known in closed form, a linear fit solved by hand through the normal
// equations, and hand-derived failures; gradients J^T r and the distance
// bound ||J^T r||_2 / lambda_min(J^T J) are evaluated by the tests.
#include "imce/kernels/optimize/least_squares.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/optimize/optimize.h"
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

constexpr std::array<LeastSquaresMethod, 2> kMethods = {
    LeastSquaresMethod::kGaussNewton, LeastSquaresMethod::kLevenbergMarquardt};

// A residual and its Jacobian given as formulas over std::vector, with
// call counters and optional failures.
struct Problem {
  std::int64_t m = 0;
  std::function<std::vector<double>(const std::vector<double>&)> r;
  std::function<std::vector<std::vector<double>>(const std::vector<double>&)>
      j;  // rows
  std::int64_t residual_calls = 0;
  std::int64_t jacobian_calls = 0;
  std::int64_t fail_residual_at = -1;
  std::int64_t fail_jacobian_at = -1;

  // J^T r at x, evaluated by the test.
  [[nodiscard]] std::vector<double> Gradient(
      const std::vector<double>& x) const {
    const std::vector<double> rv = r(x);
    const std::vector<std::vector<double>> jv = j(x);
    std::vector<double> g(x.size(), 0.0);
    for (std::size_t c = 0; c < x.size(); ++c) {
      for (std::size_t i = 0; i < rv.size(); ++i) {
        g[c] += jv[i][c] * rv[i];
      }
    }
    return g;
  }
};

struct Outcome {
  Status status;
  OptimizeReport report;
  std::vector<double> x;
};

Outcome Solve(Problem& p, const std::vector<double>& x0,
              const LeastSquaresOptions& options) {
  HostVector x = MakeVector(x0);
  Outcome out;
  out.status = MinimizeLeastSquares(
      [&p](const Vector& point, const Vector& value) {
        ++p.residual_calls;
        if (p.residual_calls == p.fail_residual_at) {
          return optimize_test::CallbackError(ErrorCode::kIo,
                                              "the residual failed");
        }
        const std::vector<double> rv = p.r(Values(point));
        for (std::size_t i = 0; i < rv.size(); ++i) {
          value(static_cast<index_t>(i)) = rv[i];
        }
        return Status::Ok();
      },
      [&p](const Vector& point, const Matrix& jacobian) {
        ++p.jacobian_calls;
        if (p.jacobian_calls == p.fail_jacobian_at) {
          return optimize_test::CallbackError(ErrorCode::kIo,
                                              "the jacobian failed");
        }
        const std::vector<std::vector<double>> jv = p.j(Values(point));
        for (std::size_t i = 0; i < jv.size(); ++i) {
          for (std::size_t c = 0; c < jv[i].size(); ++c) {
            jacobian(static_cast<index_t>(i), static_cast<index_t>(c)) =
                jv[i][c];
          }
        }
        return Status::Ok();
      },
      p.m, x.view(), options, out.report);
  out.x = Values(x.view());
  return out;
}

LeastSquaresOptions With(LeastSquaresMethod method, double tolerance = 1e-8,
                         std::int64_t max_iterations = 1000) {
  LeastSquaresOptions options;
  options.method = method;
  options.criteria.absolute_tolerance = tolerance;
  options.criteria.max_iterations = max_iterations;
  return options;
}

// a exp(b t) fitted to y_i = 2 exp(-t_i / 2), t = 0, 1/2, ..., 2.
Problem Exponential() {
  Problem p;
  p.m = 5;
  p.r = [](const std::vector<double>& x) {
    std::vector<double> r;
    for (int i = 0; i < 5; ++i) {
      const double t = 0.5 * i;
      r.push_back((x[0] * std::exp(x[1] * t)) - (2.0 * std::exp(-0.5 * t)));
    }
    return r;
  };
  p.j = [](const std::vector<double>& x) {
    std::vector<std::vector<double>> j;
    for (int i = 0; i < 5; ++i) {
      const double t = 0.5 * i;
      const double e = std::exp(x[1] * t);
      j.push_back({e, x[0] * t * e});
    }
    return j;
  };
  return p;
}

// lambda_min of the symmetric 2 x 2 matrix J^T J at x.
double SmallestEigenvalue(const Problem& p, const std::vector<double>& x) {
  const std::vector<std::vector<double>> j = p.j(x);
  double a = 0.0;
  double b = 0.0;
  double d = 0.0;
  for (const std::vector<double>& row : j) {
    a += row[0] * row[0];
    b += row[0] * row[1];
    d += row[1] * row[1];
  }
  return (0.5 * (a + d)) - std::sqrt((0.25 * (a - d) * (a - d)) + (b * b));
}

double Norm2(const std::vector<double>& v) {
  double sum = 0.0;
  for (const double e : v) {
    sum += e * e;
  }
  return std::sqrt(sum);
}

TEST(LeastSquares, BothMethodsFitExactDataWithZeroResidual) {
  // tau = 1e-12; to first order ||x - x*||_2 <= ||J^T r||_2 /
  // lambda_min(J^T J) (zero residual) with the gradient measured by the
  // test at the returned x, plus 1e-14 for the rounded data.
  constexpr double kTau = 1e-12;
  for (const LeastSquaresMethod method : kMethods) {
    Problem p = Exponential();
    const Outcome out = Solve(p, {1.0, 0.0}, With(method, kTau));
    ASSERT_TRUE(out.status.ok()) << out.status.message();
    const std::vector<double> g = p.Gradient(out.x);
    ASSERT_TRUE(std::isfinite(MaxNorm(g)));
    EXPECT_LE(MaxNorm(g), kTau);
    EXPECT_TRUE(SameBits(out.report.optimality, MaxNorm(g)));
    const double bound =
        (Norm2(g) / SmallestEigenvalue(p, {2.0, -0.5})) + 1e-14;
    EXPECT_LE(Norm2({out.x[0] - 2.0, out.x[1] + 0.5}), bound);
    EXPECT_EQ(out.report.objective_evaluations, p.residual_calls);
    EXPECT_EQ(out.report.derivative_evaluations, p.jacobian_calls);
  }
}

// r = (sin x, a (cos x - 2), y - 3) with a = 1e-3: f = (sin^2 x + a^2
// (cos x - 2)^2 + (y - 3)^2) / 2 has the minimiser (0, 3) with the nonzero
// residual ||r*|| = a and f* = a^2 / 2 (small, so that the decreases near
// the minimiser stay resolvable, optimize.h). J^T J = 1 + O(a^2) differs
// from the Hessian f''(0) = 1 + a^2: Gauss-Newton converges linearly.
constexpr double kA = 1e-3;

Problem NonzeroResidual() {
  Problem p;
  p.m = 3;
  p.r = [](const std::vector<double>& x) {
    return std::vector<double>{std::sin(x[0]), kA * (std::cos(x[0]) - 2.0),
                               x[1] - 3.0};
  };
  p.j = [](const std::vector<double>& x) {
    return std::vector<std::vector<double>>{
        {std::cos(x[0]), 0.0}, {-kA * std::sin(x[0]), 0.0}, {0.0, 1.0}};
  };
  return p;
}

TEST(LeastSquares, BothMethodsMinimizeANonzeroResidual) {
  for (const LeastSquaresMethod method : kMethods) {
    Problem p = NonzeroResidual();
    const Outcome out = Solve(p, {1.0, 0.0}, With(method));
    ASSERT_TRUE(out.status.ok()) << out.status.message();
    // J^T r = (sin x (cos x + a^2 (2 - cos x)), y - 3); the factor of
    // sin x is at least cos x >= 1 - 1e-6 near 0, so ||J^T r||_inf <= 1e-8
    // bounds |sin x| by 1e-8 / (1 - 1e-6) and |y - 3| by 1e-8.
    const std::vector<double> g = p.Gradient(out.x);
    EXPECT_LE(MaxNorm(g), 1e-8);
    EXPECT_LE(std::fabs(out.x[0]), std::asin(1e-8 / (1.0 - 1e-6)));
    EXPECT_LE(std::fabs(out.x[1] - 3.0), 1e-8);
    // f - f* = (1 + a^2) x^2 / 2 + (y - 3)^2 / 2 + O(x^4) <= 1.1e-16.
    EXPECT_LE(std::fabs(out.report.objective - (0.5 * kA * kA)), 2e-16);
  }
}

// Every accepted step, from runs limited to k = 0, 1, ... iterations (the
// iteration does not depend on the limit until it stops), with f and
// g = J^T r evaluated by the test: Gauss-Newton's Armijo condition
// f(x_{k+1}) <= f(x_k) + c_1 g^T s with s = x_{k+1} - x_k (= alpha p), and
// Levenberg-Marquardt's acceptance rho > eta >= 0, which needs
// f(x_{k+1}) < f(x_k); each with a slack of 2^-50 f(x_k) for the different
// rounding of the test's f (the minimiser forms the norm with scaling).
TEST(LeastSquares, EveryAcceptedStepDecreasesTheObjective) {
  const auto half_square = [](const std::vector<double>& r) {
    double sum = 0.0;
    for (const double v : r) {
      sum += v * v;
    }
    return 0.5 * sum;
  };
  for (const LeastSquaresMethod method : kMethods) {
    Problem full = NonzeroResidual();
    const Outcome whole = Solve(full, {1.0, 0.0}, With(method));
    ASSERT_TRUE(whole.status.ok());
    ASSERT_GE(whole.report.iterations, 3);
    std::vector<double> x = {1.0, 0.0};
    for (std::int64_t k = 1; k <= whole.report.iterations; ++k) {
      Problem p = NonzeroResidual();
      const Outcome next = Solve(p, {1.0, 0.0}, With(method, 1e-8, k));
      ASSERT_TRUE(std::isfinite(next.x[0]) && std::isfinite(next.x[1]));
      const double f = half_square(p.r(x));
      const double f_next = half_square(p.r(next.x));
      if (method == LeastSquaresMethod::kGaussNewton) {
        const std::vector<double> g = p.Gradient(x);
        const double slope =
            (g[0] * (next.x[0] - x[0])) + (g[1] * (next.x[1] - x[1]));
        EXPECT_LT(slope, 0.0) << k;
        EXPECT_LE(f_next, f + (1e-4 * slope) + (0x1p-50 * f)) << k;
      } else {
        EXPECT_LE(f_next, f + (0x1p-50 * f)) << k;
      }
      x = next.x;
    }
    EXPECT_TRUE(SameBits(x, whole.x));
  }
}

// r = M x - y, M = [[1, 0], [1, 1], [1, 2], [1, 3]], y = (1, 2, 2, 4):
// M^T M = [[4, 6], [6, 14]], M^T y = (9, 18), x* = (9/10, 9/10).
Problem LinearFit() {
  Problem p;
  p.m = 4;
  p.r = [](const std::vector<double>& x) {
    return std::vector<double>{x[0] - 1.0, x[0] + x[1] - 2.0,
                               x[0] + (2.0 * x[1]) - 2.0,
                               x[0] + (3.0 * x[1]) - 4.0};
  };
  p.j = [](const std::vector<double>&) {
    return std::vector<std::vector<double>>{
        {1.0, 0.0}, {1.0, 1.0}, {1.0, 2.0}, {1.0, 3.0}};
  };
  return p;
}

TEST(LeastSquares, GaussNewtonSolvesALinearFitInOneStep) {
  Problem p = LinearFit();
  const Outcome out =
      Solve(p, {5.0, -7.0}, With(LeastSquaresMethod::kGaussNewton));
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_EQ(out.report.iterations, 1);
  // Householder least squares is backward stable; cond(M) < 10.
  EXPECT_LE(MaxDifference(out.x, {0.9, 0.9}), 1e-14);
  Problem q = LinearFit();
  const Outcome lm =
      Solve(q, {5.0, -7.0}, With(LeastSquaresMethod::kLevenbergMarquardt));
  ASSERT_TRUE(lm.status.ok());
  EXPECT_LE(MaxNorm(q.Gradient(lm.x)), 1e-8);
  // lambda_min(M^T M) = 9 - sqrt(61) > 1.18: ||x - x*||_2 < sqrt(2) 1e-8
  // / 1.18.
  EXPECT_LE(MaxDifference(lm.x, {0.9, 0.9}), std::sqrt(2.0) * 1e-8 / 1.18);
}

// r = (x - 1, x - 2) in the first unknown only: the second column of J is
// zero, so J has rank 1.
Problem RankDeficient() {
  Problem p;
  p.m = 2;
  p.r = [](const std::vector<double>& x) {
    return std::vector<double>{x[0] - 1.0, x[0] - 2.0};
  };
  p.j = [](const std::vector<double>&) {
    return std::vector<std::vector<double>>{{1.0, 0.0}, {1.0, 0.0}};
  };
  return p;
}

TEST(LeastSquares, RankDeficiencyStopsGaussNewtonButNotTheDamping) {
  Problem p = RankDeficient();
  const Outcome gn =
      Solve(p, {0.0, 5.0}, With(LeastSquaresMethod::kGaussNewton));
  EXPECT_EQ(gn.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(gn.report.outcome, OptimizeOutcome::kLinearSolveFailure);
  EXPECT_EQ(gn.x, (std::vector<double>{0.0, 5.0}));
  EXPECT_EQ(gn.report.iterations, 0);
  Problem q = RankDeficient();
  const Outcome lm =
      Solve(q, {0.0, 5.0}, With(LeastSquaresMethod::kLevenbergMarquardt));
  ASSERT_TRUE(lm.status.ok()) << lm.status.message();
  // J^T r = (2 x - 3, 0): the stationary points have x = 3/2; the second
  // unknown is never moved (its column and gradient are zero).
  EXPECT_LE(std::fabs(lm.x[0] - 1.5), 0.5e-8);
  // Unchanged in exact arithmetic; rounding of the QR may move it slightly.
  EXPECT_LE(std::fabs(lm.x[1] - 5.0), 1e-12);
}

// r = x - 3 with the wrong-signed Jacobian -1: every step goes uphill.
Problem WrongJacobian() {
  Problem p;
  p.m = 1;
  p.r = [](const std::vector<double>& x) {
    return std::vector<double>{x[0] - 3.0};
  };
  p.j = [](const std::vector<double>&) {
    return std::vector<std::vector<double>>{{-1.0}};
  };
  return p;
}

TEST(LeastSquares, RejectedStepsEndByNameAfterTheLimit) {
  LeastSquaresOptions lm = With(LeastSquaresMethod::kLevenbergMarquardt);
  lm.max_rejections = 3;
  Problem p = WrongJacobian();
  const Outcome damped = Solve(p, {0.0}, lm);
  EXPECT_EQ(damped.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(damped.report.outcome, OptimizeOutcome::kTrustRegionFailure);
  EXPECT_EQ(damped.x, (std::vector<double>{0.0}));
  EXPECT_EQ(damped.report.rejected_steps, 4);
  EXPECT_EQ(p.residual_calls, 5);
  EXPECT_EQ(p.jacobian_calls, 1);
  LeastSquaresOptions gn = With(LeastSquaresMethod::kGaussNewton);
  gn.max_rejections = 3;
  Problem q = WrongJacobian();
  const Outcome back = Solve(q, {0.0}, gn);
  EXPECT_EQ(back.report.outcome, OptimizeOutcome::kLineSearchFailure);
  EXPECT_EQ(back.x, (std::vector<double>{0.0}));
  EXPECT_EQ(back.report.rejected_steps, 4);
  EXPECT_EQ(q.residual_calls, 5);
}

TEST(LeastSquares, CallbackFailuresKeepTheLastAcceptedIterate) {
  // A failure of the residual or the Jacobian at the first, a middle and
  // the last call. The iterate it must leave comes from runs limited to j
  // iterations (their calls of the failing function and iterates), not
  // from the failing run.
  const std::vector<double> x0 = {1.0, 0.0};
  for (const LeastSquaresMethod method : kMethods) {
    Problem whole = Exponential();
    const Outcome full = Solve(whole, x0, With(method));
    ASSERT_TRUE(full.status.ok());
    ASSERT_GE(full.report.iterations, 3);
    for (const bool jacobian : {false, true}) {
      const auto steps = optimize_test::AcceptedSteps(
          [&](std::int64_t j) {
            Problem q = Exponential();
            const Outcome limited = Solve(q, x0, With(method, 1e-8, j));
            return optimize_test::Accepted{
                jacobian ? q.jacobian_calls : q.residual_calls, limited.x, {}};
          },
          full.report.iterations);
      const std::int64_t calls =
          jacobian ? whole.jacobian_calls : whole.residual_calls;
      for (const std::int64_t fail_at : {std::int64_t{1}, calls / 2, calls}) {
        Problem p = Exponential();
        (jacobian ? p.fail_jacobian_at : p.fail_residual_at) = fail_at;
        const Outcome out = Solve(p, x0, With(method));
        const std::string where =
            std::string(jacobian ? "jacobian " : "residual ") +
            std::to_string(fail_at);
        optimize_test::ExpectSameStatus(
            out.status, optimize_test::CallbackError(
                            ErrorCode::kIo, jacobian ? "the jacobian failed"
                                                     : "the residual failed"));
        EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure)
            << where;
        const std::int64_t j = optimize_test::CompletedBefore(steps, fail_at);
        EXPECT_EQ(out.report.iterations, std::max<std::int64_t>(j, 0)) << where;
        EXPECT_TRUE(SameBits(out.x, j < 0 ? x0 : steps[j].x)) << where;
        if (!jacobian && fail_at == 1) {
          // No residual succeeded: the objective is not known.
          EXPECT_TRUE(std::isnan(out.report.objective)) << where;
        } else {
          // The report describes x: f = ||r||^2 / 2 evaluated by the test
          // (the minimiser scales its norm: equal within rounding).
          const double norm = Norm2(p.r(out.x));
          const double f = 0.5 * norm * norm;
          EXPECT_LE(std::fabs(out.report.objective - f), 0x1p-50 * f) << where;
        }
        if (j >= 0) {
          EXPECT_TRUE(
              SameBits(out.report.optimality, MaxNorm(p.Gradient(out.x))))
              << where;
        }
      }
    }
  }
}

// r(x) = x, J = 1: f = x^2 / 2.
Problem Identity() {
  Problem p;
  p.m = 1;
  p.r = [](const std::vector<double>& x) { return x; };
  p.j = [](const std::vector<double>& /*x*/) {
    return std::vector<std::vector<double>>{{1.0}};
  };
  return p;
}

TEST(LeastSquares, TheLowerLimitAppliesAtTheStartAndAtTrialPoints) {
  for (const LeastSquaresMethod method : kMethods) {
    // x_0 = 0, f(x_0) = 0 below the limit 1: unbounded at the start, one
    // residual call, no iteration.
    LeastSquaresOptions options = With(method);
    options.criteria.objective_lower_limit = 1.0;
    Problem start = Identity();
    const Outcome first = Solve(start, {0.0}, options);
    EXPECT_EQ(first.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(first.report.outcome, OptimizeOutcome::kUnboundedBelow);
    EXPECT_EQ(first.report.objective, 0.0);
    EXPECT_EQ(first.report.iterations, 0);
    EXPECT_EQ(start.residual_calls, 1);
    EXPECT_TRUE(SameBits(first.x, {0.0}));
    // x_0 = 2, f(x_0) = 2 above the limit; the first trial x = 0 (Gauss-
    // Newton exactly; Levenberg-Marquardt x = 2 mu / (1 + mu) < 1, f < 1/2)
    // falls below it: unbounded, x_0 kept, no iteration, two calls.
    Problem trial = Identity();
    const Outcome second = Solve(trial, {2.0}, options);
    EXPECT_EQ(second.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(second.report.outcome, OptimizeOutcome::kUnboundedBelow);
    EXPECT_EQ(second.report.iterations, 0);
    EXPECT_TRUE(SameBits(second.x, {2.0}));
    EXPECT_EQ(trial.residual_calls, 2);
    EXPECT_EQ(second.report.objective, 2.0);
  }
}

TEST(LeastSquares, TheRelativeToleranceSetsTheThreshold) {
  // tau_a = 0, tau_r = 1e-6: theta = 1e-6 ||J^T r(x_0)||_inf (evaluated by
  // the test); the returned iterate meets it and every earlier one (runs
  // limited to j iterations, j < K) does not.
  const std::vector<double> x0 = {1.0, 0.0};
  const Problem shape = Exponential();
  const double theta = 1e-6 * MaxNorm(shape.Gradient(x0));
  for (const LeastSquaresMethod method : kMethods) {
    LeastSquaresOptions options = With(method, 0.0);
    options.criteria.relative_tolerance = 1e-6;
    Problem p = Exponential();
    const Outcome out = Solve(p, x0, options);
    ASSERT_TRUE(out.status.ok()) << out.status.message();
    EXPECT_TRUE(SameBits(out.report.threshold, theta));
    ASSERT_GE(out.report.iterations, 1);
    EXPECT_LE(MaxNorm(p.Gradient(out.x)), theta);
    for (std::int64_t j = 0; j < out.report.iterations; ++j) {
      options.criteria.max_iterations = j;
      Problem q = Exponential();
      const Outcome before = Solve(q, x0, options);
      EXPECT_EQ(before.report.outcome, OptimizeOutcome::kIterationLimit);
      EXPECT_GT(MaxNorm(q.Gradient(before.x)), theta) << j;
    }
  }
}

TEST(LeastSquares, NotFiniteValuesEndByName) {
  for (const LeastSquaresMethod method : kMethods) {
    Problem p = LinearFit();
    p.r = [](const std::vector<double>&) {
      return std::vector<double>{std::nan(""), 0.0, 0.0, 0.0};
    };
    const Outcome r = Solve(p, {1.0, 1.0}, With(method));
    EXPECT_EQ(r.report.outcome, OptimizeOutcome::kNotFinite);
    EXPECT_EQ(p.jacobian_calls, 0);
    Problem q = LinearFit();
    q.j = [](const std::vector<double>&) {
      return std::vector<std::vector<double>>{
          {1.0, 0.0}, {1.0, INFINITY}, {1.0, 2.0}, {1.0, 3.0}};
    };
    const Outcome j = Solve(q, {1.0, 1.0}, With(method));
    EXPECT_EQ(j.report.outcome, OptimizeOutcome::kNotFinite);
    EXPECT_EQ(j.x, (std::vector<double>{1.0, 1.0}));
  }
}

TEST(LeastSquares, RunsAreDeterministic) {
  for (const LeastSquaresMethod method : kMethods) {
    Problem a = Exponential();
    Problem b = Exponential();
    const Outcome first = Solve(a, {1.0, 0.0}, With(method));
    const Outcome second = Solve(b, {1.0, 0.0}, With(method));
    EXPECT_TRUE(SameBits(first.x, second.x));
    optimize_test::ExpectSameReport(first.report, second.report);
  }
}

}  // namespace
}  // namespace imce
