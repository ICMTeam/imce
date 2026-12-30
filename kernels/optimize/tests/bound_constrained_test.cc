// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeBoundConstrained() (bound_constrained.h). Expected
// values: minimisers of quadratics on boxes derived by hand from the KKT
// conditions (a bound active, a bound inactive, a degenerate active bound
// with zero gradient), the projection of x_0, and the KKT sign conditions
// evaluated by the tests themselves at the returned point.
#include "imce/kernels/optimize/bound_constrained.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/optimize/optimize.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::HostVector;
using optimize_test::MakeVector;
using optimize_test::MaxDifference;
using optimize_test::MaxNorm;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTolerance = 1e-8;

// f = 1/2 x^T A x - b^T x up to a constant, with a symmetric A
// (row-major), written around a point c (the expected minimiser) as
// f = 1/2 d^T A d + g_c^T d, d = x - c, g_c = A c - b, so that its
// decreases stay resolvable near c (optimize.h).
struct BoxQuadratic {
  std::vector<std::vector<double>> a;
  std::vector<double> b;
  std::vector<double> c;
  std::int64_t calls = 0;
  std::int64_t fail_at = -1;

  [[nodiscard]] std::vector<double> Gradient(
      const std::vector<double>& x) const {
    std::vector<double> g(x.size(), 0.0);
    for (std::size_t i = 0; i < x.size(); ++i) {
      for (std::size_t j = 0; j < x.size(); ++j) {
        g[i] += (a[i][j] * (x[j] - c[j])) + (a[i][j] * c[j]);
      }
      g[i] -= b[i];
    }
    return g;
  }

  [[nodiscard]] double Value(const std::vector<double>& x) const {
    double value = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
      double ad = 0.0;
      double ac = 0.0;
      for (std::size_t j = 0; j < x.size(); ++j) {
        ad += a[i][j] * (x[j] - c[j]);
        ac += a[i][j] * c[j];
      }
      value += (0.5 * ad + ac - b[i]) * (x[i] - c[i]);
    }
    return value;
  }

  Status operator()(const Vector& x, double& value, const Vector& gradient) {
    ++calls;
    if (calls == fail_at) {
      return optimize_test::CallbackError(ErrorCode::kUnavailable,
                                          "the box quadratic failed");
    }
    const std::vector<double> v = Values(x);
    const std::vector<double> g = Gradient(v);
    value = Value(v);
    for (std::size_t i = 0; i < v.size(); ++i) {
      gradient(static_cast<index_t>(i)) = g[i];
    }
    return Status::Ok();
  }
};

struct Outcome {
  Status status;
  OptimizeReport report;
  std::vector<double> x;
};

Outcome Solve(BoxQuadratic& q, const std::vector<double>& x0,
              const std::vector<double>& lower,
              const std::vector<double>& upper,
              const BoundOptions& options = BoundOptions()) {
  HostVector x = MakeVector(x0);
  HostVector l = MakeVector(lower);
  HostVector u = MakeVector(upper);
  Outcome out;
  out.status = MinimizeBoundConstrained(q, l.view(), u.view(), x.view(),
                                        options, out.report);
  out.x = Values(x.view());
  return out;
}

// The KKT conditions of the box, evaluated by the test: at a lower bound
// g_i >= -tau, at an upper bound g_i <= tau, strictly inside |g_i| <= tau.
void ExpectKkt(const std::vector<double>& x, const std::vector<double>& g,
               const std::vector<double>& lower,
               const std::vector<double>& upper, double tau) {
  for (std::size_t i = 0; i < x.size(); ++i) {
    EXPECT_GE(x[i], lower[i]);
    EXPECT_LE(x[i], upper[i]);
    if (x[i] == lower[i]) {
      EXPECT_GE(g[i], -tau) << i;
    } else if (x[i] == upper[i]) {
      EXPECT_LE(g[i], tau) << i;
    } else {
      EXPECT_LE(std::fabs(g[i]), tau) << i;
    }
  }
}

TEST(BoundConstrained, SeparableQuadraticWithActiveAndInactiveBounds) {
  // f = 1/2 ||x - c||^2, c = (2, -1, 0.5), box [0, 1]^3: x* = (1, 0, 0.5)
  // with g* = (-1, 1, 0): upper bound active, lower bound active, free.
  BoxQuadratic q{
      {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {2.0, -1.0, 0.5}, {1.0, 0.0, 0.5}};
  const std::vector<double> lower = {0.0, 0.0, 0.0};
  const std::vector<double> upper = {1.0, 1.0, 1.0};
  const Outcome out = Solve(q, {0.5, 0.5, 0.0}, lower, upper);
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_EQ(out.x[0], 1.0);
  EXPECT_EQ(out.x[1], 0.0);
  EXPECT_LE(std::fabs(out.x[2] - 0.5), kTolerance);
  ExpectKkt(out.x, q.Gradient(out.x), lower, upper, kTolerance);
  EXPECT_EQ(out.report.objective_evaluations, q.calls);
}

TEST(BoundConstrained, CoupledQuadraticWithAnActiveUpperBound) {
  // f = 1/2 x^T A x - b^T x, A = [[4, 1], [1, 3]], b = (1, 2), y <= 1/2:
  // the free minimiser (1/11, 7/11) violates the bound; on y = 1/2,
  // 4 x + 1/2 - 1 = 0 gives x* = (1/8, 1/2), with g_y = 1/8 + 3/2 - 2 =
  // -3/8 <= 0 at the upper bound.
  BoxQuadratic q{{{4, 1}, {1, 3}}, {1.0, 2.0}, {0.125, 0.5}};
  const std::vector<double> lower = {-kInf, -kInf};
  const std::vector<double> upper = {kInf, 0.5};
  const Outcome out = Solve(q, {-2.0, -2.0}, lower, upper);
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_EQ(out.x[1], 0.5);
  // On the face y = 1/2 the reduced problem has curvature 4: |x - 1/8| <=
  // tau / 4.
  EXPECT_LE(std::fabs(out.x[0] - 0.125), kTolerance / 4.0);
  ExpectKkt(out.x, q.Gradient(out.x), lower, upper, kTolerance);
}

TEST(BoundConstrained, DegenerateActiveBoundWithZeroGradient) {
  // f = x^2 + (y - 1)^2 on x >= 0: x* = (0, 1) with g_x = 0 at the bound.
  BoxQuadratic q{{{2, 0}, {0, 2}}, {0.0, 2.0}, {0.0, 1.0}};
  const std::vector<double> lower = {0.0, -kInf};
  const std::vector<double> upper = {kInf, kInf};
  const Outcome out = Solve(q, {1.0, 0.0}, lower, upper);
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_LE(MaxDifference(out.x, {0.0, 1.0}), kTolerance);
  ExpectKkt(out.x, q.Gradient(out.x), lower, upper, kTolerance);
}

// ||P(x - g) - x||_inf as bound_constrained.h evaluates it, by the test:
// max_i |min(max(-g_i, l_i - x_i), u_i - x_i)|; NaN when a coordinate, a
// gradient entry or a displacement is not finite, so that no comparison
// with a threshold can pass on such a point.
double Measure(const std::vector<double>& x, const std::vector<double>& g,
               const std::vector<double>& lower,
               const std::vector<double>& upper) {
  double measure = 0.0;
  for (std::size_t i = 0; i < x.size(); ++i) {
    if (!std::isfinite(x[i]) || !std::isfinite(g[i])) {
      return std::nan("");
    }
    const double moved =
        std::min(std::max(-g[i], lower[i] - x[i]), upper[i] - x[i]);
    if (!std::isfinite(moved)) {
      return std::nan("");
    }
    measure = std::max(measure, std::fabs(moved));
  }
  return measure;
}

TEST(BoundConstrained, MeasureIsTheProjectedGradient) {
  // The reported measure of the returned point, bit for bit, and within
  // rounding of ||P(x - g) - x||_inf formed directly.
  BoxQuadratic q{
      {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {2.0, -1.0, 0.5}, {1.0, 0.0, 0.5}};
  const std::vector<double> lower = {0.0, 0.0, 0.0};
  const std::vector<double> upper = {1.0, 1.0, 1.0};
  const Outcome out = Solve(q, {0.5, 0.5, 0.0}, lower, upper);
  const std::vector<double> g = q.Gradient(out.x);
  const double measure = Measure(out.x, g, lower, upper);
  ASSERT_TRUE(std::isfinite(measure));
  EXPECT_TRUE(SameBits(out.report.optimality, measure));
  EXPECT_LE(measure, kTolerance);
  double direct = 0.0;
  for (std::size_t i = 0; i < 3; ++i) {
    const double moved =
        std::min(std::max(out.x[i] - g[i], lower[i]), upper[i]);
    direct = std::max(direct, std::fabs(moved - out.x[i]));
  }
  EXPECT_LE(std::fabs(direct - measure), 0x1p-52);
}

TEST(BoundConstrained, ASmallGradientIsNotLostToRounding) {
  // f = 2^-55 x on [0, 2] from 1, tau_a = 2^-60, tau_r = 0: 1 - 2^-55
  // rounds to 1, but the measure at x_0 is 2^-55 exactly, above tau_a. The
  // first step alpha_0 = 1 / |f'| = 2^55 projects onto the lower bound 0,
  // where the measure is 0: converged after one iteration.
  std::int64_t calls = 0;
  const auto f = [&calls](const Vector& point, double& value,
                          const Vector& gradient) {
    ++calls;
    value = 0x1p-55 * point(0);
    gradient(0) = 0x1p-55;
    return Status::Ok();
  };
  HostVector x = MakeVector({1.0});
  HostVector l = MakeVector({0.0});
  HostVector u = MakeVector({2.0});
  BoundOptions options;
  options.criteria.absolute_tolerance = 0x1p-60;
  options.criteria.relative_tolerance = 0.0;
  OptimizeReport report;
  const Status status = MinimizeBoundConstrained(f, l.view(), u.view(),
                                                 x.view(), options, report);
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_EQ(report.initial_optimality, 0x1p-55);
  EXPECT_EQ(report.iterations, 1);
  EXPECT_EQ(Values(x.view()), (std::vector<double>{0.0}));
  EXPECT_EQ(report.optimality, 0.0);
  EXPECT_EQ(calls, 2);
}

TEST(BoundConstrained, TheRelativeToleranceSetsTheThreshold) {
  // f = 1/2 ||x - b||^2 + const, b = (1000, 1/2), on [0, 1]^2 from
  // x_0 = (1, 0), written around the constrained minimiser c = (1, 1/2)
  // so that f* = 0 there: g(x_0) = (-999, -1/2) pushes into the active
  // upper bound of x_1, so the projected measure is pi(x_0) = 1/2 while
  // ||g||_inf = 999. With tau_a = 0, tau_r = 1e-3: theta = 1e-3 pi(x_0) =
  // 5e-4 (evaluated by the test); a threshold from ||g(x_0)||_inf, 0.999,
  // would already hold at x_0 and end the run with no iteration. The
  // first step alpha_0 = 1 / ||g||_inf gives exactly
  // x_1 = (1, (1/999) (1/2)) with pi = 1/2 - x_1[1] > theta; the
  // Barzilai-Borwein step 1 then reaches x_2[1] = 1/2 up to rounding.
  // Every earlier iterate fails the criterion; the returned one meets it.
  const BoxQuadratic shape{{{1, 0}, {0, 1}}, {1000.0, 0.5}, {1.0, 0.5}};
  const std::vector<double> lower = {0.0, 0.0};
  const std::vector<double> upper = {1.0, 1.0};
  const std::vector<double> x0 = {1.0, 0.0};
  ASSERT_EQ(MaxNorm(shape.Gradient(x0)), 999.0);
  const double pi0 = Measure(x0, shape.Gradient(x0), lower, upper);
  ASSERT_EQ(pi0, 0.5);
  const double theta = 1e-3 * pi0;
  BoundOptions options;
  options.criteria.absolute_tolerance = 0.0;
  options.criteria.relative_tolerance = 1e-3;
  BoxQuadratic q = shape;
  const Outcome out = Solve(q, x0, lower, upper, options);
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  EXPECT_TRUE(SameBits(out.report.threshold, theta));
  EXPECT_EQ(out.report.iterations, 2);
  const double measure = Measure(out.x, shape.Gradient(out.x), lower, upper);
  ASSERT_TRUE(std::isfinite(measure));
  EXPECT_LE(measure, theta);
  EXPECT_EQ(out.x[0], 1.0);
  for (std::int64_t j = 0; j < out.report.iterations; ++j) {
    options.criteria.max_iterations = j;
    BoxQuadratic p = shape;
    const Outcome before = Solve(p, x0, lower, upper, options);
    EXPECT_EQ(before.report.outcome, OptimizeOutcome::kIterationLimit);
    const double earlier =
        Measure(before.x, shape.Gradient(before.x), lower, upper);
    ASSERT_TRUE(std::isfinite(earlier)) << j;
    EXPECT_GT(earlier, theta) << j;
    if (j == 1) {
      // The first iterate, completely.
      const std::vector<double> x1 = {1.0, (1.0 / 999.0) * 0.5};
      EXPECT_TRUE(SameBits(before.x, x1));
      EXPECT_EQ(p.calls, 2);
      EXPECT_TRUE(SameBits(before.report.objective, shape.Value(x1)));
      EXPECT_TRUE(SameBits(before.report.optimality,
                           Measure(x1, shape.Gradient(x1), lower, upper)));
    }
  }
}

TEST(BoundConstrained, TheStartIsProjectedOntoTheBox) {
  // x_0 = (5, -5) on [0, 1]^2 with max_iterations = 0: x = P(x_0).
  BoxQuadratic q{{{1, 0}, {0, 1}}, {0.25, 0.25}, {0.25, 0.25}};
  BoundOptions options;
  options.criteria.max_iterations = 0;
  const Outcome out = Solve(q, {5.0, -5.0}, {0.0, 0.0}, {1.0, 1.0}, options);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(out.x, (std::vector<double>{1.0, 0.0}));
  EXPECT_EQ(q.calls, 1);
}

TEST(BoundConstrained, EveryAcceptedStepMeetsArmijoAlongTheArc) {
  BoxQuadratic shape{{{4, 1}, {1, 3}}, {1.0, 2.0}, {0.125, 0.5}};
  const std::vector<double> lower = {-kInf, -kInf};
  const std::vector<double> upper = {kInf, 0.5};
  BoundOptions options;
  BoxQuadratic full = shape;
  const Outcome all = Solve(full, {-2.0, -2.0}, lower, upper, options);
  ASSERT_TRUE(all.status.ok());
  ASSERT_GE(all.report.iterations, 3);
  std::vector<std::vector<double>> iterates;
  for (std::int64_t k = 0; k <= all.report.iterations; ++k) {
    options.criteria.max_iterations = k;
    BoxQuadratic q = shape;
    iterates.push_back(Solve(q, {-2.0, -2.0}, lower, upper, options).x);
  }
  for (std::size_t k = 0; k + 1 < iterates.size(); ++k) {
    double f0 = 0.0;
    double f1 = 0.0;
    HostVector g0 = MakeVector({0.0, 0.0});
    HostVector g1 = MakeVector({0.0, 0.0});
    HostVector x0 = MakeVector(iterates[k]);
    HostVector x1 = MakeVector(iterates[k + 1]);
    BoxQuadratic q = shape;
    ASSERT_TRUE(q(x0.view(), f0, g0.view()).ok());
    ASSERT_TRUE(q(x1.view(), f1, g1.view()).ok());
    double decrease = 0.0;
    for (index_t i = 0; i < 2; ++i) {
      decrease += g0.view()(i) * (x1.view()(i) - x0.view()(i));
    }
    EXPECT_LT(decrease, 0.0);
    EXPECT_LE(f1, f0 + (1e-4 * decrease) + (1e-12 * std::fabs(decrease)))
        << "step " << k;
    EXPECT_LE(iterates[k + 1][1], 0.5);
  }
}

TEST(BoundConstrained, UnboundedBelowEndsByName) {
  // f = -x on x >= 0 (no upper bound), the lower limit -100.
  std::int64_t calls = 0;
  HostVector x = MakeVector({0.0});
  HostVector l = MakeVector({0.0});
  HostVector u = MakeVector({kInf});
  BoundOptions options;
  options.criteria.objective_lower_limit = -100.0;
  OptimizeReport report;
  const Status status = MinimizeBoundConstrained(
      [&calls](const Vector& p, double& value, const Vector& g) {
        ++calls;
        value = -p(0);
        g(0) = -1.0;
        return Status::Ok();
      },
      l.view(), u.view(), x.view(), options, report);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(report.objective_evaluations, calls);
  // The steps: alpha_0 = 1 (x = 1), then Barzilai-Borwein with y = 0
  // falls back to 1 / ||g|| = 1: x = 1, 2, 3, ..., each accepted, until
  // f(101) < -100: x holds 100.
  EXPECT_EQ(Values(x.view()), (std::vector<double>{100.0}));
  EXPECT_EQ(report.iterations, 100);
  EXPECT_EQ(calls, 102);
}

TEST(BoundConstrained, CallbackFailureKeepsTheLastAcceptedIterate) {
  // A failure at the first, the third, a middle and the last call. The
  // iterate it must leave comes from runs limited to j iterations (their
  // calls and iterates), not from the failing run; x_0 = (-2, -2) is
  // projected onto the box first, P(x_0) = x_0 here.
  const BoxQuadratic shape{{{4, 1}, {1, 3}}, {1.0, 2.0}, {0.125, 0.5}};
  const std::vector<double> lower = {-kInf, -kInf};
  const std::vector<double> upper = {kInf, 0.5};
  const std::vector<double> x0 = {-2.0, -2.0};
  BoxQuadratic whole = shape;
  const Outcome full = Solve(whole, x0, lower, upper);
  ASSERT_TRUE(full.status.ok());
  const auto steps = optimize_test::AcceptedSteps(
      [&](std::int64_t j) {
        BoundOptions limited;
        limited.criteria.max_iterations = j;
        BoxQuadratic p = shape;
        const Outcome run = Solve(p, x0, lower, upper, limited);
        return optimize_test::Accepted{p.calls, run.x, {}};
      },
      full.report.iterations);
  for (const std::int64_t fail_at :
       {std::int64_t{1}, std::int64_t{3}, whole.calls / 2, whole.calls}) {
    BoxQuadratic q = shape;
    q.fail_at = fail_at;
    const Outcome out = Solve(q, x0, lower, upper);
    optimize_test::ExpectSameStatus(
        out.status, optimize_test::CallbackError(ErrorCode::kUnavailable,
                                                 "the box quadratic failed"));
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure);
    const std::int64_t j = optimize_test::CompletedBefore(steps, fail_at);
    EXPECT_EQ(out.report.iterations, std::max<std::int64_t>(j, 0))
        << "fail_at " << fail_at;
    EXPECT_TRUE(SameBits(out.x, j < 0 ? x0 : steps[j].x))
        << "fail_at " << fail_at;
    if (fail_at == 1) {
      // No value succeeded: the objective is not known.
      EXPECT_TRUE(std::isnan(out.report.objective)) << "fail_at " << fail_at;
    } else {
      EXPECT_TRUE(SameBits(out.report.objective, shape.Value(out.x)))
          << "fail_at " << fail_at;
    }
  }
}

TEST(BoundConstrained, RunsAreDeterministic) {
  BoxQuadratic a{{{4, 1}, {1, 3}}, {1.0, 2.0}, {0.125, 0.5}};
  BoxQuadratic b = a;
  const Outcome first = Solve(a, {-2.0, -2.0}, {-kInf, -kInf}, {kInf, 0.5});
  const Outcome second = Solve(b, {-2.0, -2.0}, {-kInf, -kInf}, {kInf, 0.5});
  EXPECT_TRUE(SameBits(first.x, second.x));
  optimize_test::ExpectSameReport(first.report, second.report);
}

}  // namespace
}  // namespace imce
