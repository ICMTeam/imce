// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeNewton() (newton_optimize.h). Expected values: the
// closed-form minimisers of a quadratic and of the Rosenbrock function,
// the shifts of Nocedal and Wright's Algorithm 3.3 and the trust-region
// iterates of one-dimensional problems derived by hand (every quantity in
// them is a binary fraction, so the iterates are exact), and conditions
// evaluated by the tests themselves.
#include "imce/kernels/optimize/newton_optimize.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/optimize/optimize.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::HostVector;
using optimize_test::MakeVector;
using optimize_test::Matrix;
using optimize_test::MaxDifference;
using optimize_test::MaxNorm;
using optimize_test::Quadratic;
using optimize_test::Rosenbrock;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;

constexpr double kTolerance = 1e-8;
constexpr double kRosenbrockDistance = 1e-7;
// One Newton step on the quadratic: the Cholesky solve is backward stable,
// so the error is a few units of rounding times cond(A) ~ 2 and |x*| < 1.
constexpr double kOneStepError = 1e-14;
constexpr double kWolfeSlack = 1e-12;

struct Outcome {
  Status status;
  OptimizeReport report;
  std::vector<double> x;
};

NewtonOptimizeOptions With(NewtonOptimizeGlobalization globalization,
                           std::int64_t max_iterations = 1000) {
  NewtonOptimizeOptions options;
  options.globalization = globalization;
  options.criteria.max_iterations = max_iterations;
  return options;
}

// A one-dimensional problem given by formulas, with a Hessian that may be
// deliberately wrong (a poor model) and call counters.
struct Scalar {
  std::function<double(double)> f;
  std::function<double(double)> df;
  std::function<double(double)> hessian;
  std::int64_t calls = 0;
  std::int64_t hessian_calls = 0;
  std::int64_t fail_hessian_at = -1;

  Status operator()(const Vector& x, double& value, const Vector& g) {
    ++calls;
    value = f(x(0));
    g(0) = df(x(0));
    return Status::Ok();
  }
};

Outcome RunScalar(Scalar& s, double x0, const NewtonOptimizeOptions& options) {
  HostVector x = MakeVector({x0});
  Outcome out;
  out.status = MinimizeNewton(
      s,
      [&s](const Vector& point, const Matrix& h) {
        ++s.hessian_calls;
        if (s.hessian_calls == s.fail_hessian_at) {
          return Status(ErrorCode::kInvalidState, "the hessian failed");
        }
        h(0, 0) = s.hessian(point(0));
        return Status::Ok();
      },
      x.view(), options, out.report);
  out.x = Values(x.view());
  return out;
}

Outcome RunQuadratic(Quadratic& q, const std::vector<double>& x0,
                     const NewtonOptimizeOptions& options,
                     std::int64_t* hessian_calls = nullptr) {
  HostVector x = MakeVector(x0);
  Outcome out;
  out.status = MinimizeNewton(
      q,
      [hessian_calls](const Vector& /*x*/, const Matrix& h) {
        if (hessian_calls != nullptr) {
          ++*hessian_calls;
        }
        h(0, 0) = 4.0;
        h(1, 0) = 1.0;
        h(0, 1) = 1.0;
        h(1, 1) = 3.0;
        return Status::Ok();
      },
      x.view(), options, out.report);
  out.x = Values(x.view());
  return out;
}

Outcome RunRosenbrock(Rosenbrock& r, const std::vector<double>& x0,
                      const NewtonOptimizeOptions& options) {
  HostVector x = MakeVector(x0);
  Outcome out;
  out.status = MinimizeNewton(
      r, [&r](const Vector& p, const Matrix& h) { return r.Hessian(p, h); },
      x.view(), options, out.report);
  out.x = Values(x.view());
  return out;
}

constexpr std::array<NewtonOptimizeGlobalization, 2> kBoth = {
    NewtonOptimizeGlobalization::kLineSearch,
    NewtonOptimizeGlobalization::kTrustRegion};

TEST(NewtonOptimize, LineSearchTakesTheExactNewtonStepOnAQuadratic) {
  Quadratic q;
  std::int64_t hessians = 0;
  const Outcome out =
      RunQuadratic(q, {2.0, -3.0},
                   With(NewtonOptimizeGlobalization::kLineSearch), &hessians);
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_EQ(out.report.iterations, 1);
  EXPECT_EQ(out.report.hessian_shifts, 0);
  EXPECT_LE(MaxDifference(out.x, {1.0 / 11.0, 7.0 / 11.0}), kOneStepError);
  EXPECT_EQ(hessians, 1);
  EXPECT_EQ(out.report.derivative_evaluations, 1);
  EXPECT_EQ(out.report.objective_evaluations, q.calls);
}

TEST(NewtonOptimize, BothGlobalizationsMinimizeRosenbrock) {
  for (const NewtonOptimizeGlobalization globalization : kBoth) {
    Rosenbrock r;
    const Outcome out = RunRosenbrock(r, {-1.2, 1.0}, With(globalization));
    ASSERT_TRUE(out.status.ok()) << out.status.message();
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kConverged);
    const double norm = optimize_test::RosenbrockGradientNorm(out.x);
    EXPECT_LE(norm, kTolerance);
    EXPECT_TRUE(SameBits(out.report.optimality, norm));
    EXPECT_LE(MaxDifference(out.x, {1.0, 1.0}), kRosenbrockDistance);
    EXPECT_EQ(out.report.objective_evaluations, r.calls);
    EXPECT_EQ(out.report.derivative_evaluations, r.hessian_calls);
  }
}

TEST(NewtonOptimize, EveryLineSearchStepMeetsTheStrongWolfeConditions) {
  NewtonOptimizeOptions options =
      With(NewtonOptimizeGlobalization::kLineSearch);
  Rosenbrock full;
  const Outcome all = RunRosenbrock(full, {-1.2, 1.0}, options);
  ASSERT_TRUE(all.status.ok());
  ASSERT_GE(all.report.iterations, 5);
  std::vector<std::vector<double>> iterates;
  for (std::int64_t k = 0; k <= all.report.iterations; ++k) {
    options.criteria.max_iterations = k;
    Rosenbrock r;
    iterates.push_back(RunRosenbrock(r, {-1.2, 1.0}, options).x);
  }
  EXPECT_TRUE(SameBits(iterates.back(), all.x));
  for (std::size_t k = 0; k + 1 < iterates.size(); ++k) {
    double f0 = 0.0;
    double f1 = 0.0;
    std::vector<double> g0;
    std::vector<double> g1;
    Rosenbrock::Evaluate(iterates[k], f0, g0);
    Rosenbrock::Evaluate(iterates[k + 1], f1, g1);
    double slope0 = 0.0;
    double slope1 = 0.0;
    for (std::size_t i = 0; i < 2; ++i) {
      const double s = iterates[k + 1][i] - iterates[k][i];
      slope0 += g0[i] * s;
      slope1 += g1[i] * s;
    }
    ASSERT_LT(slope0, 0.0);
    const double slack = kWolfeSlack * std::fabs(slope0);
    EXPECT_LE(f1, f0 + (1e-4 * slope0) + slack) << "step " << k;
    EXPECT_LE(std::fabs(slope1), (-0.9 * slope0) + slack) << "step " << k;
  }
}

TEST(NewtonOptimize, ShiftedCholeskyFollowsAlgorithm33) {
  namespace in = internal_optimize_newton;
  Array<double, 2> h = *internal_optimize::HostMatrix(2, 2);
  Array<double, 2> l = *internal_optimize::HostMatrix(2, 2);
  // diag(-1, 2): beta = 1e-3 * 2, tau_0 = beta - (-1), and
  // diag(beta, 3 + beta) is positive definite at once.
  h.view()(0, 0) = -1.0;
  h.view()(1, 1) = 2.0;
  double tau = 0.0;
  ASSERT_TRUE(in::ShiftedCholesky(h.view(), l.view(), tau));
  EXPECT_EQ(tau, (1e-3 * 2.0) - (-1.0));
  // [[1, 2], [2, 1]] (eigenvalues 3 and -1): positive diagonal, so
  // tau_0 = 0, then beta = 2e-3 doubled until tau > 1: 2e-3 * 2^9.
  h.view()(0, 0) = 1.0;
  h.view()(1, 0) = 2.0;
  h.view()(0, 1) = 2.0;
  h.view()(1, 1) = 1.0;
  ASSERT_TRUE(in::ShiftedCholesky(h.view(), l.view(), tau));
  EXPECT_EQ(tau, (1e-3 * 2.0) * 512.0);
}

TEST(NewtonOptimize, AnIndefiniteHessianIsShiftedAndCounted) {
  // f = x^4/4 - x^2/2 + y^2 from (0.1, 1): f''(0.1) = 3 (0.01) - 1 < 0.
  HostVector x = MakeVector({0.1, 1.0});
  std::int64_t calls = 0;
  OptimizeReport report;
  const Status status = MinimizeNewton(
      [&calls](const Vector& p, double& value, const Vector& g) {
        ++calls;
        const double a = p(0);
        value = (a * a * a * a / 4.0) - (a * a / 2.0) + (p(1) * p(1));
        g(0) = (a * a * a) - a;
        g(1) = 2.0 * p(1);
        return Status::Ok();
      },
      [](const Vector& p, const Matrix& h) {
        h(0, 0) = (3.0 * p(0) * p(0)) - 1.0;
        h(1, 0) = 0.0;
        h(0, 1) = 0.0;
        h(1, 1) = 2.0;
        return Status::Ok();
      },
      x.view(), With(NewtonOptimizeGlobalization::kLineSearch), report);
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_GE(report.hessian_shifts, 1);
  const std::vector<double> v = Values(x.view());
  // The minimisers are (+-1, 0); |g| <= 1e-8 there means |x| within
  // 1e-8 / f''(1) = 5e-9 of 1 to first order.
  EXPECT_LE(std::fabs(std::fabs(v[0]) - 1.0), 1e-8);
  EXPECT_LE(std::fabs(v[1]), 1e-8);
  EXPECT_LE(MaxNorm({(v[0] * v[0] * v[0]) - v[0], 2.0 * v[1]}), kTolerance);
  EXPECT_EQ(report.objective_evaluations, calls);
}

TEST(NewtonOptimize, AZeroHessianFallsBackToSteepestDescent) {
  // f = x^2 with a Hessian callback returning 0: d = -g = -2,
  // alpha_0 = 1 / 2 lands on 0 exactly, where the slope is 0.
  Scalar s{[](double x) { return x * x; }, [](double x) { return 2.0 * x; },
           [](double) { return 0.0; }};
  const Outcome out =
      RunScalar(s, 1.0, With(NewtonOptimizeGlobalization::kLineSearch));
  ASSERT_TRUE(out.status.ok());
  EXPECT_EQ(out.x, (std::vector<double>{0.0}));
  EXPECT_EQ(out.report.iterations, 1);
  EXPECT_EQ(out.report.hessian_shifts, 1);
  EXPECT_EQ(s.calls, 2);
}

TEST(NewtonOptimize, TrustRegionRadiusDoublesOnTheBoundary) {
  // f = x^2, H = 2 (the model is exact, rho = 1), x_0 = 10, Delta_0 = 1:
  // boundary steps -1, -2, -4 with Delta doubling to 8, then the
  // interior Newton step -3: the iterates 9, 7, 3, 0.
  const std::vector<double> expected = {10.0, 9.0, 7.0, 3.0, 0.0};
  for (std::int64_t k = 0; k <= 4; ++k) {
    Scalar s{[](double x) { return x * x; }, [](double x) { return 2.0 * x; },
             [](double) { return 2.0; }};
    const Outcome out =
        RunScalar(s, 10.0, With(NewtonOptimizeGlobalization::kTrustRegion, k));
    EXPECT_EQ(out.x[0], expected[static_cast<std::size_t>(k)]) << "k " << k;
    EXPECT_EQ(out.report.rejected_steps, 0);
    if (k == 4) {
      EXPECT_TRUE(out.status.ok());
      EXPECT_EQ(out.report.iterations, 4);
      EXPECT_EQ(s.calls, 5);
    } else {
      EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit);
    }
  }
}

TEST(NewtonOptimize, TrustRegionRejectsAndShrinks) {
  // f = x^4 with the poor model H = 1/2, x_0 = 1, Delta_0 = 2: the
  // boundary step -2 gives f(-1) = 1 = f(1), rho = 0: rejected, Delta =
  // 2/4; the boundary step -1/2 gives f(1/2) = 1/16 with predicted
  // reduction 31/16: rho = 15/31 in [1/4, 3/4], accepted, Delta kept.
  NewtonOptimizeOptions options =
      With(NewtonOptimizeGlobalization::kTrustRegion, 1);
  options.initial_radius = 2.0;
  Scalar s{[](double x) { return x * x * x * x; },
           [](double x) { return 4.0 * x * x * x; },
           [](double) { return 0.5; }};
  const Outcome out = RunScalar(s, 1.0, options);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(out.x, (std::vector<double>{0.5}));
  EXPECT_EQ(out.report.iterations, 1);
  EXPECT_EQ(out.report.rejected_steps, 1);
  EXPECT_EQ(s.calls, 3);
  EXPECT_EQ(s.hessian_calls, 1);
  // With no rejection allowed the first one ends the minimisation.
  options.max_rejections = 0;
  Scalar t = s;
  t.calls = 0;
  t.hessian_calls = 0;
  const Outcome failed = RunScalar(t, 1.0, options);
  EXPECT_EQ(failed.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(failed.report.outcome, OptimizeOutcome::kTrustRegionFailure);
  EXPECT_EQ(failed.x, (std::vector<double>{1.0}));
  EXPECT_EQ(failed.report.rejected_steps, 1);
  EXPECT_EQ(t.calls, 2);
}

TEST(NewtonOptimize, NegativeCurvatureReachesTheBoundaryUntilUnbounded) {
  // f = -x^2, H = -2, x_0 = 1, Delta_0 = 1: each step follows the negative
  // curvature to the boundary with rho = 1 and doubles Delta: the iterates
  // 2, 4, ..., 512; the trial 1024 has f below -10^6.
  NewtonOptimizeOptions options =
      With(NewtonOptimizeGlobalization::kTrustRegion);
  options.criteria.objective_lower_limit = -1e6;
  Scalar s{[](double x) { return -x * x; }, [](double x) { return -2.0 * x; },
           [](double) { return -2.0; }};
  const Outcome out = RunScalar(s, 1.0, options);
  EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(out.x, (std::vector<double>{512.0}));
  EXPECT_EQ(out.report.iterations, 9);
  EXPECT_EQ(out.report.objective, -512.0 * 512.0);
  // The line search: tau = 2e-3 + 2, d = 2 / 2e-3, the first trial is
  // already below the limit and nothing is accepted.
  NewtonOptimizeOptions line = With(NewtonOptimizeGlobalization::kLineSearch);
  line.criteria.objective_lower_limit = -1e6;
  Scalar t = s;
  t.calls = 0;
  const Outcome ls = RunScalar(t, 1.0, line);
  EXPECT_EQ(ls.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(ls.x, (std::vector<double>{1.0}));
  EXPECT_EQ(ls.report.hessian_shifts, 1);
  EXPECT_EQ(t.calls, 2);
}

TEST(NewtonOptimize, HessianFailuresEndByName) {
  for (const NewtonOptimizeGlobalization globalization : kBoth) {
    // A failing Hessian at the second iterate: its Status, unchanged, and
    // x the first accepted iterate.
    Scalar s{[](double x) { return x * x * x * x; },
             [](double x) { return 4.0 * x * x * x; },
             [](double x) { return 12.0 * x * x; }};
    s.fail_hessian_at = 2;
    const Outcome out = RunScalar(s, 1.0, With(globalization));
    EXPECT_EQ(out.status.code(), ErrorCode::kInvalidState);
    EXPECT_EQ(out.status.message(), "the hessian failed");
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure);
    Scalar p = s;
    p.calls = 0;
    p.hessian_calls = 0;
    p.fail_hessian_at = -1;
    const Outcome prefix = RunScalar(p, 1.0, With(globalization, 1));
    EXPECT_TRUE(SameBits(out.x, prefix.x));
    EXPECT_EQ(out.report.iterations, 1);
    // A Hessian that is not finite.
    Scalar n{[](double x) { return x * x; }, [](double x) { return 2.0 * x; },
             [](double) { return std::nan(""); }};
    const Outcome nan = RunScalar(n, 1.0, With(globalization));
    EXPECT_EQ(nan.report.outcome, OptimizeOutcome::kNotFinite);
    EXPECT_EQ(nan.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(nan.x, (std::vector<double>{1.0}));
  }
}

TEST(NewtonOptimize, RunsAreDeterministic) {
  for (const NewtonOptimizeGlobalization globalization : kBoth) {
    Rosenbrock a;
    Rosenbrock b;
    const Outcome first = RunRosenbrock(a, {-1.2, 1.0}, With(globalization));
    const Outcome second = RunRosenbrock(b, {-1.2, 1.0}, With(globalization));
    EXPECT_TRUE(SameBits(first.x, second.x));
    optimize_test::ExpectSameReport(first.report, second.report);
  }
}

}  // namespace
}  // namespace imce
