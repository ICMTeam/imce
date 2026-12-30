// SPDX-License-Identifier: Apache-2.0
// Tests of MinimizeNelderMead() (nelder_mead.h). Expected values: the
// points of each operation of the Lagarias et al. iteration worked out by
// hand on small simplices whose coordinates are exact in binary (relative
// step 1 from x0 = 1 gives the vertices 1 and 2), and the boundaries of the
// simplex criterion on functions whose values are exact.
#include "imce/kernels/optimize/nelder_mead.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/kernels/optimize/optimize.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::MakeVector;
using optimize_test::MaxDifference;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;

using Vec = std::vector<double>;

// A function given by a formula, which records every point it is called at
// and can fail at one call.
struct Recorder {
  explicit Recorder(std::function<double(const Vec&)> function)
      : f(std::move(function)) {}

  std::function<double(const Vec&)> f;
  std::vector<Vec> points;
  std::int64_t fail_at = -1;

  Status operator()(const Vector& x, double& value) {
    points.push_back(Values(x));
    if (static_cast<std::int64_t>(points.size()) == fail_at) {
      return optimize_test::CallbackError(ErrorCode::kEndOfFile,
                                          "the function failed");
    }
    value = f(points.back());
    return Status::Ok();
  }
};

struct Outcome {
  Status status;
  OptimizeReport report;
  Vec x;
};

Outcome Solve(Recorder& r, const Vec& x0, const NelderMeadOptions& options) {
  optimize_test::HostVector x = MakeVector(x0);
  Outcome out;
  out.status = MinimizeNelderMead(r, x.view(), options, out.report);
  out.x = Values(x.view());
  return out;
}

NelderMeadOptions Unit(std::int64_t iterations) {
  NelderMeadOptions options;
  options.relative_step = 1.0;
  options.max_iterations = iterations;
  return options;
}

// One iteration from the simplex {1, 2} of f: the evaluated points, the
// best vertex after it and the number of shrinks.
struct OneDimensional {
  const char* name;
  std::function<double(const Vec&)> f;
  std::vector<double> points;
  double best;
  double best_value;
  std::int64_t shrinks;
};

double Table(const Vec& x) {
  static const std::map<double, double> values = {
      {1.0, 1.0}, {2.0, 2.0}, {0.0, 3.0}, {1.5, 5.0}};
  const auto it = values.find(x[0]);
  return it == values.end() ? std::nan("") : it->second;
}

TEST(NelderMead, EachOperationEvaluatesTheHandDerivedPoints) {
  const std::vector<OneDimensional> cases = {
      // f(0) = 25 < f(1) = 36: expansion to 3*1 - 2*2 = -1, f = 16 < 25.
      {"expansion",
       [](const Vec& x) { return (x[0] + 5) * (x[0] + 5); },
       {1.0, 2.0, 0.0, -1.0},
       -1.0,
       16.0,
       0},
      // f(1) = 0.16 <= f(0) = 0.36 < f(2) = 1.96: outside contraction to
      // (3*1 - 2)/2 = 0.5, f = 0.01 <= 0.36.
      {"outside",
       [](const Vec& x) { return (x[0] - 0.6) * (x[0] - 0.6); },
       {1.0, 2.0, 0.0, 0.5},
       0.5,
       (0.5 - 0.6) * (0.5 - 0.6),
       0},
      // Ordered {2, 1}; f(3) = 1.96 >= f(1) = 0.36: inside contraction to
      // (2 + 1)/2 = 1.5, f = 0.01 < 0.36.
      {"inside",
       [](const Vec& x) { return (x[0] - 1.6) * (x[0] - 1.6); },
       {1.0, 2.0, 3.0, 1.5},
       1.5,
       (1.5 - 1.6) * (1.5 - 1.6),
       0},
      // f(0) = 3 >= 2, f(1.5) = 5 is not < 2: shrink, 2 -> 1.5.
      {"shrink", Table, {1.0, 2.0, 0.0, 1.5, 1.5}, 1.0, 1.0, 1},
  };
  for (const OneDimensional& c : cases) {
    Recorder r{c.f};
    const Outcome out = Solve(r, {1.0}, Unit(1));
    EXPECT_EQ(out.status.code(), ErrorCode::kNumerical) << c.name;
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit) << c.name;
    ASSERT_EQ(r.points.size(), c.points.size()) << c.name;
    for (std::size_t i = 0; i < c.points.size(); ++i) {
      EXPECT_EQ(r.points[i], (Vec{c.points[i]})) << c.name << " " << i;
    }
    EXPECT_EQ(out.x, (Vec{c.best})) << c.name;
    EXPECT_EQ(out.report.objective, c.best_value) << c.name;
    EXPECT_EQ(out.report.iterations, 1) << c.name;
    EXPECT_EQ(out.report.shrinks, c.shrinks) << c.name;
    EXPECT_EQ(out.report.objective_evaluations,
              static_cast<std::int64_t>(r.points.size()))
        << c.name;
  }
}

TEST(NelderMead, ReflectionAndInsideContractionInTwoDimensions) {
  // Vertices (1,1) 0, (2,1) 1, (1,2) 2. Centroid (1.5, 1), x_r = (2, 0),
  // f = 0.5 in [0, 1): reflection. Ordered (1,1), (2,0), (2,1); centroid
  // (1.5, 0.5), x_r = (1, 0), f = 3 >= 1: inside contraction to
  // (1.75, 0.75), f = 0.25 < 1.
  const std::map<Vec, double> values = {
      {{1.0, 1.0}, 0.0}, {{2.0, 1.0}, 1.0}, {{1.0, 2.0}, 2.0},
      {{2.0, 0.0}, 0.5}, {{1.0, 0.0}, 3.0}, {{1.75, 0.75}, 0.25}};
  Recorder r{[&values](const Vec& x) {
    const auto it = values.find(x);
    return it == values.end() ? std::nan("") : it->second;
  }};
  const Outcome out = Solve(r, {1.0, 1.0}, Unit(2));
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit);
  const std::vector<Vec> expected = {{1.0, 1.0}, {2.0, 1.0}, {1.0, 2.0},
                                     {2.0, 0.0}, {1.0, 0.0}, {1.75, 0.75}};
  EXPECT_EQ(r.points, expected);
  EXPECT_EQ(out.x, (Vec{1.0, 1.0}));
  EXPECT_EQ(out.report.objective, 0.0);
  EXPECT_EQ(out.report.iterations, 2);
  EXPECT_EQ(out.report.shrinks, 0);
  // max |v_i - v_0|: (1.75, 0.75) - (1, 1) gives 0.75, (2, 0) - (1, 1) 1.
  EXPECT_EQ(out.report.optimality, 1.0);
  EXPECT_EQ(out.report.initial_optimality, 1.0);
}

TEST(NelderMead, TheCriterionIsJudgedAtItsBoundaries) {
  // A constant: the simplex {1, 2} has size 1 and spread 0.
  NelderMeadOptions options = Unit(10);
  options.point_tolerance = 1.0;
  Recorder constant{[](const Vec&) { return 0.0; }};
  Outcome out = Solve(constant, {1.0}, options);
  EXPECT_TRUE(out.status.ok());
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kConverged);
  EXPECT_EQ(out.report.iterations, 0);
  EXPECT_EQ(out.report.objective_evaluations, 2);
  EXPECT_EQ(out.report.optimality, 1.0);
  // Just below 1: x_r = 0 and x_cc = 1.5 are not better, the shrink gives
  // {1, 1.5} of size 0.5.
  options.point_tolerance = std::nextafter(1.0, 0.0);
  Recorder again{[](const Vec&) { return 0.0; }};
  out = Solve(again, {1.0}, options);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kConverged);
  EXPECT_EQ(out.report.iterations, 1);
  EXPECT_EQ(out.report.shrinks, 1);
  EXPECT_EQ(out.report.objective_evaluations, 5);
  EXPECT_EQ(out.report.optimality, 0.5);
  // f = x: size 1 and spread 1 at the start.
  options = Unit(1);
  options.point_tolerance = 10.0;
  options.value_tolerance = 1.0;
  Recorder line{[](const Vec& x) { return x[0]; }};
  out = Solve(line, {1.0}, options);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kConverged);
  EXPECT_EQ(out.report.iterations, 0);
  options.value_tolerance = std::nextafter(1.0, 0.0);
  Recorder below{[](const Vec& x) { return x[0]; }};
  out = Solve(below, {1.0}, options);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(out.report.iterations, 1);
  EXPECT_EQ(out.x, (Vec{-1.0}));
}

TEST(NelderMead, MinimisesAQuadraticAndRosenbrock) {
  // The claim: from the stated starts, kConverged within 1e-6 of the
  // minimiser.
  Recorder quadratic{[](const Vec& x) {
    const double d0 = x[0] - (1.0 / 11.0);
    const double d1 = x[1] - (7.0 / 11.0);
    return 0.5 * (4.0 * d0 * d0 + 2.0 * d0 * d1 + 3.0 * d1 * d1);
  }};
  const Outcome q = Solve(quadratic, {1.0, 1.0}, NelderMeadOptions());
  ASSERT_TRUE(q.status.ok()) << q.status.message();
  EXPECT_EQ(q.report.outcome, OptimizeOutcome::kConverged);
  EXPECT_LE(q.report.optimality, 1e-8);
  EXPECT_LE(MaxDifference(q.x, {1.0 / 11.0, 7.0 / 11.0}), 1e-6);
  EXPECT_EQ(q.report.objective_evaluations,
            static_cast<std::int64_t>(quadratic.points.size()));
  Recorder rosenbrock{[](const Vec& x) {
    const double a = x[1] - (x[0] * x[0]);
    const double b = 1.0 - x[0];
    return (100.0 * a * a) + (b * b);
  }};
  const Outcome r = Solve(rosenbrock, {-1.2, 1.0}, NelderMeadOptions());
  ASSERT_TRUE(r.status.ok()) << r.status.message();
  EXPECT_EQ(r.report.outcome, OptimizeOutcome::kConverged);
  EXPECT_LE(MaxDifference(r.x, {1.0, 1.0}), 1e-6);
  EXPECT_EQ(r.report.objective_evaluations,
            static_cast<std::int64_t>(rosenbrock.points.size()));
}

TEST(NelderMead, UnboundedBelowEndsByName) {
  // f = x from {1, 2}: expansions to -1, then -5 (x_r = -3); then
  // x_r = -9 >= -10 and x_e = -13 < -10.
  NelderMeadOptions options = Unit(100);
  options.objective_lower_limit = -10.0;
  Recorder r{[](const Vec& x) { return x[0]; }};
  const Outcome out = Solve(r, {1.0}, options);
  EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kUnboundedBelow);
  const std::vector<Vec> expected = {{1.0},  {2.0},  {0.0},  {-1.0},
                                     {-3.0}, {-5.0}, {-9.0}, {-13.0}};
  EXPECT_EQ(r.points, expected);
  EXPECT_EQ(out.x, (Vec{-5.0}));
  EXPECT_EQ(out.report.objective, -5.0);
  EXPECT_EQ(out.report.iterations, 2);
  // Below the limit at x0: objective holds that value, x is unchanged.
  Recorder start{[](const Vec& x) { return x[0]; }};
  const Outcome first = Solve(start, {-20.0}, options);
  EXPECT_EQ(first.report.outcome, OptimizeOutcome::kUnboundedBelow);
  EXPECT_EQ(first.x, (Vec{-20.0}));
  EXPECT_EQ(first.report.objective, -20.0);
  EXPECT_EQ(start.points.size(), 1U);
}

TEST(NelderMead, ValuesThatAreNotFiniteCountAsInfinity) {
  // The expansion point -1 returns NaN: as +inf it is not below f_r = 25,
  // so the reflection 0 is kept.
  Recorder r{[](const Vec& x) {
    return x[0] == -1.0 ? std::nan("") : (x[0] + 5) * (x[0] + 5);
  }};
  const Outcome out = Solve(r, {1.0}, Unit(1));
  EXPECT_EQ(r.points.size(), 4U);
  EXPECT_EQ(out.x, (Vec{0.0}));
  EXPECT_EQ(out.report.objective, 25.0);
  // The expansion point returns -inf: as +inf (not -inf, which would be
  // below f_r and below every limit) the reflection 0 is kept.
  Recorder minus{[](const Vec& x) {
    return x[0] == -1.0 ? -std::numeric_limits<double>::infinity()
                        : (x[0] + 5) * (x[0] + 5);
  }};
  const Outcome kept = Solve(minus, {1.0}, Unit(1));
  EXPECT_EQ(kept.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(kept.x, (Vec{0.0}));
  EXPECT_EQ(kept.report.objective, 25.0);
  // A NaN vertex of the initial simplex: the vertices (1, 1) f = 1,
  // (2, 1) NaN, (1, 2) f = 1/2 are ordered (1, 2), (1, 1), (2, 1) when NaN
  // counts as +inf (a raw NaN would compare false and stay in place, and
  // (1, 1) would be first); the spread is then +inf.
  Recorder vertex{[](const Vec& x) {
    if (x == Vec{2.0, 1.0}) {
      return std::nan("");
    }
    return x == Vec{1.0, 2.0} ? 0.5 : 1.0;
  }};
  NelderMeadOptions options = Unit(0);
  const Outcome ordered = Solve(vertex, {1.0, 1.0}, options);
  EXPECT_EQ(ordered.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(ordered.x, (Vec{1.0, 2.0}));
  EXPECT_EQ(ordered.report.objective, 0.5);
  // With every tolerance huge the infinite spread still prevents
  // convergence.
  options.point_tolerance = 100.0;
  options.value_tolerance = 100.0;
  Recorder again{vertex.f};
  const Outcome spread = Solve(again, {1.0, 1.0}, options);
  EXPECT_EQ(spread.report.outcome, OptimizeOutcome::kIterationLimit);
  // A vertex of the initial simplex at +inf is ordered last.
  Recorder inf{[](const Vec& x) {
    return x[0] == 2.0 ? std::numeric_limits<double>::infinity() : x[0];
  }};
  const Outcome second = Solve(inf, {1.0}, Unit(0));
  EXPECT_EQ(second.report.outcome, OptimizeOutcome::kIterationLimit);
  EXPECT_EQ(second.x, (Vec{1.0}));
}

TEST(NelderMead, NotFiniteStartsEndByName) {
  Recorder nan_x{[](const Vec&) { return 0.0; }};
  Outcome out = Solve(nan_x, {std::nan("")}, NelderMeadOptions());
  EXPECT_EQ(out.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kNotFinite);
  EXPECT_TRUE(nan_x.points.empty());
  Recorder inf_f{
      [](const Vec&) { return std::numeric_limits<double>::infinity(); }};
  out = Solve(inf_f, {3.0}, NelderMeadOptions());
  EXPECT_EQ(out.report.outcome, OptimizeOutcome::kNotFinite);
  EXPECT_EQ(out.x, (Vec{3.0}));
  EXPECT_EQ(inf_f.points.size(), 1U);
  EXPECT_EQ(out.report.objective_evaluations, 1);
}

TEST(NelderMead, CallbackFailureKeepsTheLastCompleteSimplex) {
  // A failure at the first, the third (still in the initial simplex), a
  // middle and the last call. The best vertex it must leave comes from
  // runs limited to j iterations (their calls and best vertices), not from
  // the failing run; a failure while the initial simplex is built leaves
  // x_0.
  const auto f = [](const Vec& x) {
    const double a = x[1] - (x[0] * x[0]);
    const double b = 1.0 - x[0];
    return (100.0 * a * a) + (b * b);
  };
  const Vec x0 = {-1.2, 1.0};
  NelderMeadOptions options;
  options.max_iterations = 40;
  Recorder whole{f};
  const Outcome full = Solve(whole, x0, options);
  const auto calls = static_cast<std::int64_t>(whole.points.size());
  ASSERT_GT(calls, 6);
  const auto steps = optimize_test::AcceptedSteps(
      [&](std::int64_t j) {
        NelderMeadOptions limited = options;
        limited.max_iterations = j;
        Recorder p{f};
        const Outcome run = Solve(p, x0, limited);
        return optimize_test::Accepted{
            static_cast<std::int64_t>(p.points.size()), run.x, {}};
      },
      full.report.iterations);
  for (const std::int64_t fail_at :
       {std::int64_t{1}, std::int64_t{3}, calls / 2, calls}) {
    Recorder r{f};
    r.fail_at = fail_at;
    const Outcome out = Solve(r, x0, options);
    optimize_test::ExpectSameStatus(
        out.status, optimize_test::CallbackError(ErrorCode::kEndOfFile,
                                                 "the function failed"));
    EXPECT_EQ(out.report.outcome, OptimizeOutcome::kCallbackFailure);
    EXPECT_EQ(out.report.objective_evaluations, fail_at);
    const std::int64_t j = optimize_test::CompletedBefore(steps, fail_at);
    EXPECT_EQ(out.report.iterations, std::max<std::int64_t>(j, 0)) << fail_at;
    EXPECT_TRUE(SameBits(out.x, j < 0 ? x0 : steps[j].x)) << fail_at;
    if (fail_at == 1) {
      // No value succeeded: the objective is not known.
      EXPECT_TRUE(std::isnan(out.report.objective)) << fail_at;
    } else {
      // f at the returned point (x_0 while the simplex is being built).
      EXPECT_TRUE(SameBits(out.report.objective, f(out.x))) << fail_at;
    }
  }
}

TEST(NelderMead, RunsAreDeterministic) {
  const auto f = [](const Vec& x) {
    const double a = x[1] - (x[0] * x[0]);
    const double b = 1.0 - x[0];
    return (100.0 * a * a) + (b * b);
  };
  Recorder a{f};
  Recorder b{f};
  const Outcome first = Solve(a, {-1.2, 1.0}, NelderMeadOptions());
  const Outcome second = Solve(b, {-1.2, 1.0}, NelderMeadOptions());
  EXPECT_TRUE(SameBits(first.x, second.x));
  optimize_test::ExpectSameReport(first.report, second.report);
}

}  // namespace
}  // namespace imce
