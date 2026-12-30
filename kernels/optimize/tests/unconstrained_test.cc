// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeUnconstrained() (unconstrained.h) and the strong Wolfe
// line search of optimize.h. Expected values: the minimiser A^{-1} b of a
// convex quadratic in closed form, the minimiser (1, 1) of the Rosenbrock
// function, conditions evaluated by the tests themselves at the returned
// iterates, hand-derived directions and counts, and the dense BFGS inverse
// update formula for the two-loop recursion.
#include "imce/kernels/optimize/unconstrained.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <string>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/optimize/optimize.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::HostVector;
using optimize_test::MakeVector;
using optimize_test::MaxDifference;
using optimize_test::MaxNorm;
using optimize_test::Quadratic;
using optimize_test::Rosenbrock;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;

// The quadratic's minimiser x* = (1/11, 7/11) and the smallest eigenvalue
// (7 - sqrt(5)) / 2: ||x - x*||_2 <= ||g||_2 / lambda_min.
std::vector<double> QuadraticMinimizer() { return {1.0 / 11.0, 7.0 / 11.0}; }
double QuadraticLambdaMin() { return (7.0 - std::sqrt(5.0)) / 2.0; }
// The default absolute tolerance on ||grad f||_inf.
constexpr double kTolerance = 1e-8;
// The distance bound claimed for the Rosenbrock minimiser (1, 1): the
// asymptotic bound sqrt(2) tau / lambda_min(H*) = 3.5e-8 with a margin.
constexpr double kRosenbrockDistance = 1e-7;
// Slack of the test's own Wolfe checks, relative to |g_k^T s_k|: the test
// forms s_k = x_{k+1} - x_k, which differs from alpha d_k by rounding.
constexpr double kWolfeSlack = 1e-12;

struct Outcome {
  Status status;
  OptimizeReport report;
  std::vector<double> x;
};

template <typename Problem>
Outcome Minimize(Problem& problem, const std::vector<double>& x0,
                 const UnconstrainedOptions& options) {
  HostVector x = MakeVector(x0);
  Outcome run;
  run.status = MinimizeUnconstrained(problem, x.view(), options, run.report);
  run.x = Values(x.view());
  return run;
}

UnconstrainedOptions With(UnconstrainedMethod method, double curvature = 0.9,
                          std::int64_t max_iterations = 1000) {
  UnconstrainedOptions options;
  options.method = method;
  options.line_search.curvature = curvature;
  options.criteria.max_iterations = max_iterations;
  return options;
}

constexpr std::array<UnconstrainedMethod, 3> kMethods = {
    UnconstrainedMethod::kGradientDescent,
    UnconstrainedMethod::kConjugateGradient, UnconstrainedMethod::kLbfgs};

TEST(Unconstrained, EachMethodMinimizesTheQuadratic) {
  for (const UnconstrainedMethod method : kMethods) {
    Quadratic q;
    const Outcome run = Minimize(q, {2.0, -3.0}, With(method));
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_EQ(run.report.outcome, OptimizeOutcome::kConverged);
    // The test's own gradient at the returned point.
    double value = 0.0;
    std::vector<double> g;
    Quadratic::Evaluate(run.x, value, g);
    EXPECT_LE(MaxNorm(g), kTolerance);
    EXPECT_TRUE(SameBits(run.report.optimality, MaxNorm(g)));
    EXPECT_TRUE(SameBits(run.report.objective, value));
    const double bound =
        (std::numbers::sqrt2 * kTolerance / QuadraticLambdaMin()) + 1e-15;
    EXPECT_LE(MaxDifference(run.x, QuadraticMinimizer()), bound);
    EXPECT_EQ(run.report.objective_evaluations, q.calls);
    EXPECT_GE(run.report.iterations, 1);
  }
}

TEST(Unconstrained, ConjugateGradientsAndLbfgsMinimizeRosenbrock) {
  const UnconstrainedOptions cases[] = {
      With(UnconstrainedMethod::kConjugateGradient, 0.1),
      With(UnconstrainedMethod::kLbfgs)};
  for (const UnconstrainedOptions& options : cases) {
    Rosenbrock r;
    const Outcome run = Minimize(r, {-1.2, 1.0}, options);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_EQ(run.report.outcome, OptimizeOutcome::kConverged);
    EXPECT_LE(optimize_test::RosenbrockGradientNorm(run.x), kTolerance);
    EXPECT_TRUE(SameBits(run.report.optimality,
                         optimize_test::RosenbrockGradientNorm(run.x)));
    EXPECT_LE(MaxDifference(run.x, {1.0, 1.0}), kRosenbrockDistance);
    EXPECT_EQ(run.report.objective_evaluations, r.calls);
  }
}

// Collects x_0, ..., x_K by runs limited to k = 0, ..., K iterations (the
// iteration does not depend on the limit until it stops).
template <typename Problem>
std::vector<std::vector<double>> Iterates(const std::vector<double>& x0,
                                          UnconstrainedOptions options,
                                          std::int64_t& total) {
  Problem full;
  const Outcome run = Minimize(full, x0, options);
  EXPECT_TRUE(run.status.ok());
  total = run.report.iterations;
  std::vector<std::vector<double>> iterates;
  for (std::int64_t k = 0; k <= total; ++k) {
    options.criteria.max_iterations = k;
    Problem p;
    const Outcome limited = Minimize(p, x0, options);
    if (k < total) {
      EXPECT_EQ(limited.report.outcome, OptimizeOutcome::kIterationLimit);
      EXPECT_EQ(limited.status.code(), ErrorCode::kNumerical);
    }
    EXPECT_EQ(limited.report.iterations, k);
    iterates.push_back(limited.x);
  }
  EXPECT_TRUE(SameBits(iterates.back(), run.x));
  return iterates;
}

template <typename Problem>
void ExpectStrongWolfe(const std::vector<std::vector<double>>& iterates,
                       const LineSearchOptions& line_search) {
  for (std::size_t k = 0; k + 1 < iterates.size(); ++k) {
    double f0 = 0.0;
    double f1 = 0.0;
    std::vector<double> g0;
    std::vector<double> g1;
    Problem::Evaluate(iterates[k], f0, g0);
    Problem::Evaluate(iterates[k + 1], f1, g1);
    double slope0 = 0.0;
    double slope1 = 0.0;
    for (std::size_t i = 0; i < g0.size(); ++i) {
      const double s = iterates[k + 1][i] - iterates[k][i];
      slope0 += g0[i] * s;
      slope1 += g1[i] * s;
    }
    ASSERT_LT(slope0, 0.0) << "step " << k << " is not a descent step";
    const double slack = kWolfeSlack * std::fabs(slope0);
    EXPECT_LE(f1, f0 + (line_search.sufficient_decrease * slope0) + slack)
        << "Armijo fails at step " << k;
    EXPECT_LE(std::fabs(slope1), (-line_search.curvature * slope0) + slack)
        << "strong curvature fails at step " << k;
  }
}

TEST(Unconstrained, EveryAcceptedStepMeetsTheStrongWolfeConditions) {
  std::int64_t total = 0;
  const UnconstrainedOptions gd = With(UnconstrainedMethod::kGradientDescent);
  ExpectStrongWolfe<Quadratic>(Iterates<Quadratic>({2.0, -3.0}, gd, total),
                               gd.line_search);
  EXPECT_GE(total, 2);
  const UnconstrainedOptions cg =
      With(UnconstrainedMethod::kConjugateGradient, 0.1);
  ExpectStrongWolfe<Rosenbrock>(Iterates<Rosenbrock>({-1.2, 1.0}, cg, total),
                                cg.line_search);
  EXPECT_GE(total, 10);
  const UnconstrainedOptions lbfgs = With(UnconstrainedMethod::kLbfgs);
  ExpectStrongWolfe<Rosenbrock>(Iterates<Rosenbrock>({-1.2, 1.0}, lbfgs, total),
                                lbfgs.line_search);
  EXPECT_GE(total, 10);
}

TEST(Unconstrained, AStationaryStartEndsAtOnce) {
  Quadratic q;
  const Outcome run =
      Minimize(q, QuadraticMinimizer(), With(UnconstrainedMethod::kLbfgs));
  // The gradient at the rounded minimiser is of the order of 1e-16.
  ASSERT_TRUE(run.status.ok());
  EXPECT_EQ(run.report.iterations, 0);
  EXPECT_EQ(q.calls, 1);
  EXPECT_TRUE(SameBits(run.x, QuadraticMinimizer()));
}

// The dense BFGS inverse H = V_m^T ... (gamma I) ... V_m + ..., built
// pair by pair from the oldest: H <- (I - rho s y^T) H (I - rho y s^T)
// + rho s s^T, with gamma of the newest pair.
std::vector<double> DenseDirection(const std::vector<std::vector<double>>& s,
                                   const std::vector<std::vector<double>>& y,
                                   const std::vector<double>& g) {
  const std::size_t n = g.size();
  const std::size_t m = s.size();
  double sy = 0.0;
  double yy = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    sy += s[m - 1][i] * y[m - 1][i];
    yy += y[m - 1][i] * y[m - 1][i];
  }
  std::vector<std::vector<double>> h(n, std::vector<double>(n, 0.0));
  for (std::size_t i = 0; i < n; ++i) {
    h[i][i] = sy / yy;
  }
  for (std::size_t p = 0; p < m; ++p) {
    double d = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
      d += s[p][i] * y[p][i];
    }
    const double rho = 1.0 / d;
    // V = I - rho y s^T; H <- V^T H V + rho s s^T.
    std::vector<std::vector<double>> v(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = 0; j < n; ++j) {
        v[i][j] = (i == j ? 1.0 : 0.0) - (rho * y[p][i] * s[p][j]);
      }
    }
    std::vector<std::vector<double>> next(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = 0; j < n; ++j) {
        double sum = rho * s[p][i] * s[p][j];
        for (std::size_t a = 0; a < n; ++a) {
          for (std::size_t b = 0; b < n; ++b) {
            sum += v[a][i] * h[a][b] * v[b][j];
          }
        }
        next[i][j] = sum;
      }
    }
    h = next;
  }
  std::vector<double> d(n, 0.0);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      d[i] -= h[i][j] * g[j];
    }
  }
  return d;
}

TEST(Unconstrained, TwoLoopRecursionEqualsTheDenseInverse) {
  namespace iu = internal_optimize_unconstrained;
  const std::vector<std::vector<double>> s = {
      {1.0, 0.5, -0.25}, {-0.5, 1.0, 0.75}, {0.25, -0.5, 1.0}};
  const std::vector<std::vector<double>> y = {
      {2.0, 0.25, 0.5}, {-0.25, 3.0, 1.0}, {0.75, -0.5, 2.5}};
  const std::vector<double> g = {0.3, -1.1, 0.7};
  for (const std::int64_t capacity : {3, 2}) {
    iu::LbfgsMemory memory;
    ASSERT_TRUE(iu::AllocateLbfgs(3, capacity, memory).ok());
    for (std::size_t p = 0; p < s.size(); ++p) {
      HostVector sp = MakeVector(s[p]);
      HostVector yp = MakeVector(y[p]);
      ASSERT_TRUE(iu::PushPair(memory, sp.view(), yp.view()));
    }
    EXPECT_EQ(memory.count, capacity);
    HostVector gv = MakeVector(g);
    HostVector d = MakeVector({0.0, 0.0, 0.0});
    iu::LbfgsDirection(memory, gv.view(), d.view());
    const std::size_t first = s.size() - static_cast<std::size_t>(capacity);
    const std::vector<double> expected = DenseDirection(
        {s.begin() + static_cast<std::ptrdiff_t>(first), s.end()},
        {y.begin() + static_cast<std::ptrdiff_t>(first), y.end()}, g);
    // Both are O(1) sums of O(1) terms: agreement to 1e-14 absolute.
    EXPECT_LE(MaxDifference(Values(d.view()), expected), 1e-14)
        << "capacity " << capacity;
  }
}

TEST(Unconstrained, PairsWithoutCurvatureAreSkipped) {
  namespace iu = internal_optimize_unconstrained;
  iu::LbfgsMemory memory;
  ASSERT_TRUE(iu::AllocateLbfgs(2, 4, memory).ok());
  HostVector s0 = MakeVector({1.0, 0.0});
  HostVector y0 = MakeVector({2.0, 0.0});
  ASSERT_TRUE(iu::PushPair(memory, s0.view(), y0.view()));
  HostVector g = MakeVector({1.0, 1.0});
  HostVector before = MakeVector({0.0, 0.0});
  iu::LbfgsDirection(memory, g.view(), before.view());
  // s^T y = 0, s^T y < 0, and 0 < s^T y = 2^-60 <= 2^-52 ||s|| ||y||.
  const std::vector<std::vector<double>> ys = {
      {0.0, 1.0}, {-1.0, 0.0}, {0x1p-60, 1.0}};
  for (const std::vector<double>& yv : ys) {
    HostVector s = MakeVector({1.0, 0.0});
    HostVector y = MakeVector(yv);
    EXPECT_FALSE(iu::PushPair(memory, s.view(), y.view()));
    EXPECT_EQ(memory.count, 1);
    EXPECT_EQ(memory.newest, 0);
    HostVector after = MakeVector({0.0, 0.0});
    iu::LbfgsDirection(memory, g.view(), after.view());
    EXPECT_TRUE(SameBits(Values(after.view()), Values(before.view())));
  }
}

TEST(Unconstrained, ASkippedPairIsCounted) {
  // f = (x - 1)^2 / 2 + 2^54 x y from (0, 0): g_0 = (-1, 0), the first
  // L-BFGS step d = (1, 0) with alpha_0 = 1 / ||d||_inf = 1 lands on
  // (1, 0), f = 0, g_1 = (0, 2^54) (Armijo holds, g_1^T d = 0). The pair
  // s = (1, 0), y = (1, 2^54) has s^T y = 1 below the floor
  // 2^-52 ||s||_2 ||y||_2 = 4: skipped and counted once.
  std::int64_t calls = 0;
  const auto f = [&calls](const Vector& point, double& value,
                          const Vector& gradient) {
    ++calls;
    const double x = point(0);
    const double y = point(1);
    value = (0.5 * (x - 1.0) * (x - 1.0)) + (0x1p54 * x * y);
    gradient(0) = (x - 1.0) + (0x1p54 * y);
    gradient(1) = 0x1p54 * x;
    return Status::Ok();
  };
  HostVector x = MakeVector({0.0, 0.0});
  OptimizeReport report;
  const Status status = MinimizeUnconstrained(
      f, x.view(), With(UnconstrainedMethod::kLbfgs, 0.9, 1), report);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(Values(x.view()), (std::vector<double>{1.0, 0.0}));
  EXPECT_EQ(report.iterations, 1);
  EXPECT_EQ(report.skipped_updates, 1);
  EXPECT_EQ(report.objective_evaluations, 2);
  EXPECT_EQ(calls, 2);
}

TEST(Unconstrained, TheRelativeToleranceSetsTheThreshold) {
  // tau_a = 0, tau_r = 1e-3: theta = 1e-3 ||g(x_0)||_inf (evaluated by the
  // test); the run stops at the first iterate with ||g||_inf <= theta: the
  // returned one meets it and every earlier one (runs limited to j
  // iterations, j < K) does not.
  const std::vector<double> x0 = {2.0, -3.0};
  double value = 0.0;
  std::vector<double> g;
  Quadratic::Evaluate(x0, value, g);
  const double theta = 1e-3 * MaxNorm(g);
  for (const UnconstrainedMethod method : kMethods) {
    UnconstrainedOptions options = With(method);
    options.criteria.absolute_tolerance = 0.0;
    options.criteria.relative_tolerance = 1e-3;
    Quadratic q;
    const Outcome run = Minimize(q, x0, options);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_TRUE(SameBits(run.report.threshold, theta));
    ASSERT_GE(run.report.iterations, 1);
    Quadratic::Evaluate(run.x, value, g);
    EXPECT_LE(MaxNorm(g), theta);
    for (std::int64_t j = 0; j < run.report.iterations; ++j) {
      options.criteria.max_iterations = j;
      Quadratic p;
      const Outcome before = Minimize(p, x0, options);
      EXPECT_EQ(before.report.outcome, OptimizeOutcome::kIterationLimit);
      Quadratic::Evaluate(before.x, value, g);
      EXPECT_GT(MaxNorm(g), theta) << j;
    }
  }
}

TEST(Unconstrained, PolakRibierePlusDirectionAndRestart) {
  namespace iu = internal_optimize_unconstrained;
  const UnconstrainedOptions options =
      With(UnconstrainedMethod::kConjugateGradient);
  iu::UnconstrainedScratch scratch;
  ASSERT_TRUE(iu::AllocateUnconstrained(2, options, scratch).ok());
  const auto set = [](const Array<double, 1>& a, double x0, double x1) {
    a.view()(0) = x0;
    a.view()(1) = x1;
  };
  // beta = g^T (g - g_old) / g_old^T g_old = (0, 1) . (-1, 1) / 1 = 1:
  // d = -g + d_prev = (-1, -1), a descent direction.
  set(scratch.g_old, 1.0, 0.0);
  set(scratch.g, 0.0, 1.0);
  set(scratch.d, -1.0, 0.0);
  OptimizeReport report;
  (void)iu::Direction(options, 1, -1.0, scratch, report);
  EXPECT_EQ(Values(scratch.d.view()), (std::vector<double>{-1.0, -1.0}));
  EXPECT_EQ(report.restarts, 0);
  // beta = (2, 0) . (1, 0) / 1 = 2 and d = -(2, 0) + 2 (3, 0) = (4, 0):
  // g^T d = 8 >= 0, replaced by -g and counted.
  set(scratch.g_old, 1.0, 0.0);
  set(scratch.g, 2.0, 0.0);
  set(scratch.d, 3.0, 0.0);
  const double alpha = iu::Direction(options, 1, -1.0, scratch, report);
  EXPECT_EQ(Values(scratch.d.view()), (std::vector<double>{-2.0, 0.0}));
  EXPECT_EQ(report.restarts, 1);
  EXPECT_EQ(alpha, 0.5);  // 1 / ||d||_inf after a restart
  // With g_old = (0, 3) and g = (0, 1): g^T (g - g_old) / g_old^T g_old
  // = -2 / 9 < 0, so beta = max(0, -2/9) = 0 and d = -g.
  set(scratch.g_old, 0.0, 3.0);
  set(scratch.g, 0.0, 1.0);
  set(scratch.d, 5.0, 5.0);
  (void)iu::Direction(options, 1, -1.0, scratch, report);
  EXPECT_EQ(Values(scratch.d.view()), (std::vector<double>{0.0, -1.0}));
  EXPECT_EQ(report.restarts, 1);
}

// f(x) = -x_0 + x_1^2 is unbounded below along x_0.
struct Unbounded {
  std::int64_t calls = 0;
  Status operator()(const Vector& x, double& value, const Vector& g) {
    ++calls;
    value = -x(0) + (x(1) * x(1));
    g(0) = -1.0;
    g(1) = 2.0 * x(1);
    return Status::Ok();
  }
};

TEST(Unconstrained, UnboundedBelowEndsByName) {
  for (const UnconstrainedMethod method : kMethods) {
    Unbounded u;
    UnconstrainedOptions options = With(method);
    options.criteria.objective_lower_limit = -1000.0;
    const Outcome run = Minimize(u, {0.0, 0.0}, options);
    EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(run.report.outcome, OptimizeOutcome::kUnboundedBelow);
    // d_0 = (1, 0), alpha_0 = 1, doubled while the slope stays -1: the
    // trials alpha = 1, 2, ..., 1024 (11), the last below -1000; none is
    // accepted, so x stays x_0.
    EXPECT_EQ(u.calls, 12);
    EXPECT_EQ(run.report.objective_evaluations, 12);
    EXPECT_EQ(run.report.iterations, 0);
    EXPECT_EQ(run.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(run.report.objective, 0.0);
  }
}

TEST(Unconstrained, LineSearchFailureByName) {
  Rosenbrock r;
  UnconstrainedOptions options = With(UnconstrainedMethod::kGradientDescent);
  options.line_search.max_evaluations = 1;
  const Outcome run = Minimize(r, {-1.2, 1.0}, options);
  // The first trial (-0.2, 1.408...) raises f from 24.2 to about 188.6:
  // sufficient decrease fails and no evaluation is left.
  EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(run.report.outcome, OptimizeOutcome::kLineSearchFailure);
  EXPECT_EQ(r.calls, 2);
  EXPECT_EQ(run.x, (std::vector<double>{-1.2, 1.0}));
  EXPECT_EQ(run.report.iterations, 0);
}

TEST(Unconstrained, NotFiniteStartsEndByName) {
  Quadratic q;
  const Outcome nan_x =
      Minimize(q, {std::nan(""), 0.0}, With(UnconstrainedMethod::kLbfgs));
  EXPECT_EQ(nan_x.report.outcome, OptimizeOutcome::kNotFinite);
  EXPECT_EQ(nan_x.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(q.calls, 0);
  EXPECT_TRUE(std::isnan(nan_x.x[0]));
  EXPECT_EQ(nan_x.x[1], 0.0);
  Quadratic q2;
  q2.nan_at = 1;
  const Outcome nan_f =
      Minimize(q2, {1.0, 1.0}, With(UnconstrainedMethod::kLbfgs));
  EXPECT_EQ(nan_f.report.outcome, OptimizeOutcome::kNotFinite);
  EXPECT_EQ(q2.calls, 1);
  EXPECT_EQ(nan_f.x, (std::vector<double>{1.0, 1.0}));
}

TEST(Unconstrained, CallbackFailureKeepsTheLastAcceptedIterate) {
  // The iterate a failure at call k must leave comes from runs limited to
  // j iterations (their calls and iterates), not from the failing run.
  const std::vector<double> x0 = {2.0, -3.0};
  for (const UnconstrainedMethod method : kMethods) {
    Quadratic whole;
    const Outcome full = Minimize(whole, x0, With(method));
    ASSERT_TRUE(full.status.ok());
    ASSERT_GE(whole.calls, 4);
    const auto steps = optimize_test::AcceptedSteps(
        [&](std::int64_t j) {
          Quadratic p;
          const Outcome limited = Minimize(p, x0, With(method, 0.9, j));
          return optimize_test::Accepted{p.calls, limited.x, {}};
        },
        full.report.iterations);
    for (const std::int64_t fail_at :
         {std::int64_t{1}, std::int64_t{2}, whole.calls / 2, whole.calls}) {
      Quadratic q;
      q.fail_at = fail_at;
      const Outcome run = Minimize(q, x0, With(method));
      const std::string where = "method " +
                                std::to_string(static_cast<int>(method)) +
                                " fail_at " + std::to_string(fail_at);
      optimize_test::ExpectSameStatus(
          run.status, optimize_test::CallbackError(ErrorCode::kConfiguration,
                                                   "the quadratic failed"));
      EXPECT_EQ(run.report.outcome, OptimizeOutcome::kCallbackFailure) << where;
      EXPECT_EQ(q.calls, fail_at) << where;
      EXPECT_EQ(run.report.objective_evaluations, fail_at) << where;
      const std::int64_t j = optimize_test::CompletedBefore(steps, fail_at);
      EXPECT_EQ(run.report.iterations, std::max<std::int64_t>(j, 0)) << where;
      EXPECT_TRUE(SameBits(run.x, j < 0 ? x0 : steps[j].x)) << where;
      // The report describes x: f evaluated by the test; no value is
      // known when the first call failed.
      double value = 0.0;
      std::vector<double> g;
      Quadratic::Evaluate(run.x, value, g);
      if (fail_at == 1) {
        EXPECT_TRUE(std::isnan(run.report.objective)) << where;
      } else {
        EXPECT_TRUE(SameBits(run.report.objective, value)) << where;
        EXPECT_TRUE(SameBits(run.report.optimality, MaxNorm(g))) << where;
      }
    }
  }
}

TEST(Unconstrained, ANonFiniteTrialIsRejectedAndTheSearchGoesOn) {
  for (const UnconstrainedMethod method : kMethods) {
    Quadratic q;
    q.nan_at = 2;  // the first trial point of the first line search
    const Outcome run = Minimize(q, {2.0, -3.0}, With(method));
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    double value = 0.0;
    std::vector<double> g;
    Quadratic::Evaluate(run.x, value, g);
    EXPECT_LE(MaxNorm(g), kTolerance);
  }
}

TEST(Unconstrained, RunsAreDeterministic) {
  for (const UnconstrainedMethod method : kMethods) {
    Rosenbrock a;
    Rosenbrock b;
    const UnconstrainedOptions options = With(method, 0.1, 50);
    const Outcome first = Minimize(a, {-1.2, 1.0}, options);
    const Outcome second = Minimize(b, {-1.2, 1.0}, options);
    EXPECT_TRUE(SameBits(first.x, second.x));
    optimize_test::ExpectSameReport(first.report, second.report);
    EXPECT_EQ(first.status.code(), second.status.code());
  }
}

TEST(Unconstrained, OptionsAreCopiedSoXMayLieOverThem) {
  // x is a one-element view of the sufficient-decrease constant c_1 = 1e-4,
  // which every line search reads. f = (x - 3)^2 / 2 from x_0 = 1e-4: with
  // the options copied, c_1 stays 1e-4 and gradient descent converges to 3
  // (f'' = 1, so |x - 3| = |f'| <= 1e-8). Had the line search read the
  // caller's options, c_1 would become the iterate (> 1 after the first
  // step), which no step of a convex quadratic can satisfy.
  UnconstrainedOptions options = With(UnconstrainedMethod::kGradientDescent);
  ASSERT_EQ(options.line_search.sufficient_decrease, 1e-4);
  const Vector x =
      optimize_test::ViewAt(&options.line_search.sufficient_decrease, 1);
  std::int64_t calls = 0;
  const auto shifted = [&calls](const Vector& point, double& value,
                                const Vector& gradient) {
    ++calls;
    const double d = point(0) - 3.0;
    value = 0.5 * d * d;
    gradient(0) = d;
    return Status::Ok();
  };
  OptimizeReport report;
  const Status status = MinimizeUnconstrained(shifted, x, options, report);
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_EQ(report.outcome, OptimizeOutcome::kConverged);
  EXPECT_GE(report.iterations, 2);
  EXPECT_LE(std::fabs(x(0) - 3.0), kTolerance);
  EXPECT_EQ(report.objective_evaluations, calls);
}

}  // namespace
}  // namespace imce
