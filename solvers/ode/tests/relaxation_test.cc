// SPDX-License-Identifier: Apache-2.0
// solvers.ode Solve() on the relaxation model: every frozen error of
// benchmark A (benchmarks/references/A, CTX-REF-A) reproduced through
// Solve() with the frozen observation times, the stability refusals, the
// refusals of the arguments (nothing written, nothing charged), the work,
// and the samples at the level times.
#include "imce/solvers/ode/relaxation.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "ode_test_util.h"

namespace imce {
namespace {

using ode_test::Bits;
using ode_test::Exact;
using ode_test::HostVector;
using ode_test::Integer;
using ode_test::Member;
using ode_test::MethodNamed;
using ode_test::Number;
using ode_test::Text;

// The rounding budget of N steps: one rounding unit of a state of size
// about 1 per step, as in kernels/time/tests/reference_test.cc. Solve()
// and the reference script round differently (t_i + dt against
// (i + 1)/N, Newton against the closed form of backward Euler).
double RoundingBudget(std::int64_t n) {
  return static_cast<double>(n) * std::ldexp(1.0, -52);
}

// The relative part of the comparison with the frozen errors, as in
// kernels/time/tests/reference_test.cc.
constexpr double kRelative = 1.0e-9;

// Whether a refused solve left the solution as it was: endpoint and every
// work counter (compared as bytes).
void ExpectUnchanged(const OdeSolution& before, const OdeSolution& after,
                     const char* what) {
  EXPECT_EQ(Bits(before.endpoint), Bits(after.endpoint)) << what;
  EXPECT_EQ(std::memcmp(&before.time_work, &after.time_work, sizeof(TimeWork)),
            0)
      << what;
  EXPECT_EQ(std::memcmp(&before.observe_work, &after.observe_work,
                        sizeof(ObserveWork)),
            0)
      << what;
}

struct Solved {
  Status status;
  double endpoint = 0.0;
  std::vector<double> samples;
  TimeWork time_work;
  ObserveWork observe_work;
};

Solved SolveA(OdeMethod method, double eps, std::int64_t n,
              const std::vector<double>& times) {
  RelaxationModel model;
  model.epsilon = eps;
  OdeStrategy strategy;
  strategy.method = method;
  strategy.steps = n;
  HostVector at(times);
  HostVector samples(times.size(), -7.0);
  OdeContext context;
  context.sample_times = at.view();
  OdeSolution solution;
  solution.samples = samples.view();
  Solved solved;
  solved.status = Solve(model, strategy, context, solution);
  solved.endpoint = solution.endpoint;
  solved.samples = samples.values();
  solved.time_work = solution.time_work;
  solved.observe_work = solution.observe_work;
  return solved;
}

// Whether a frozen method is explicit, as cases.json says (not as the
// code under test says).
std::map<std::string, bool> FrozenExplicit() {
  const Json cases = ode_test::ReadJson("benchmarks/references/A/cases.json");
  const Json& methods = Member(cases, "methods");
  std::map<std::string, bool> out;
  for (std::size_t i = 0; i < methods.size(); ++i) {
    const Json& method = **methods.At(i);
    const Result<bool> is_explicit = Member(method, "explicit").AsBool();
    EXPECT_TRUE(is_explicit.ok());
    out[Text(method, "id")] = is_explicit.ok() && *is_explicit;
  }
  EXPECT_EQ(out.size(), 3U);
  return out;
}

// Every frozen error: the stable cases within the rounding budget plus
// 1e-9 relative of the frozen error, the unstable ones (explicit with
// r = 1/(N eps) >= 2, the stability frozen in cases.json) refused.
TEST(SolveRelaxation, ReproducesEveryFrozenErrorOfBenchmarkA) {
  const Json expected =
      ode_test::ReadJson("benchmarks/references/A/expected.json");
  const Json& errors = Member(expected, "errors");
  ASSERT_EQ(errors.size(), 180U);
  const std::map<std::string, bool> frozen_explicit = FrozenExplicit();
  std::map<std::string, std::vector<double>> sets;
  int compared = 0;
  int refused = 0;
  double largest = 0.0;
  for (std::size_t row = 0; row < errors.size(); ++row) {
    const Json& entry = **errors.At(row);
    const std::string method_id = Text(entry, "method");
    const std::string eps_text = Text(entry, "epsilon");
    const std::int64_t n = Integer(entry, "N");
    const double eps = std::stod(eps_text);
    const OdeMethod method = MethodNamed(method_id);
    if (!sets.contains(eps_text)) {
      sets.emplace(eps_text, ode_test::ObservationTimes(expected, eps_text));
    }
    const std::vector<double>& times = sets.at(eps_text);
    const Solved solved = SolveA(method, eps, n, times);
    const double r = 1.0 / (static_cast<double>(n) * eps);
    if (frozen_explicit.at(method_id) && !(r < 2.0)) {
      EXPECT_EQ(solved.status.code(), ErrorCode::kInvalidArgument)
          << method_id << " eps=" << eps_text << " N=" << n;
      OdeSolution untouched;
      untouched.time_work = solved.time_work;
      untouched.observe_work = solved.observe_work;
      untouched.endpoint = solved.endpoint;
      ExpectUnchanged(OdeSolution{}, untouched, method_id.c_str());
      for (const double sample : solved.samples) {
        EXPECT_EQ(sample, -7.0);
      }
      ++refused;
      continue;
    }
    ASSERT_TRUE(solved.status.ok())
        << method_id << " eps=" << eps_text << " N=" << n << ": "
        << solved.status.message();
    ++compared;
    EXPECT_EQ(solved.time_work.steps, n);
    EXPECT_EQ(solved.time_work.failed_steps, 0);
    const double endpoint_error = std::fabs(solved.endpoint - Exact(1.0, eps));
    double sampled_max = 0.0;
    for (std::size_t k = 0; k < times.size(); ++k) {
      // fmax() would drop a NaN.
      ASSERT_TRUE(std::isfinite(solved.samples[k])) << k;
      sampled_max = std::fmax(
          sampled_max, std::fabs(solved.samples[k] - Exact(times[k], eps)));
    }
    const double endpoint = Number(entry, "endpoint_error");
    const double sampled = Number(entry, "sampled_max_error");
    const double budget = RoundingBudget(n);
    const double endpoint_difference = std::fabs(endpoint_error - endpoint);
    const double sampled_difference = std::fabs(sampled_max - sampled);
    largest =
        std::fmax(largest, std::fmax(endpoint_difference, sampled_difference));
    EXPECT_LE(endpoint_difference, budget + (kRelative * endpoint))
        << method_id << " eps=" << eps_text << " N=" << n;
    EXPECT_LE(sampled_difference, budget + (kRelative * sampled))
        << method_id << " eps=" << eps_text << " N=" << n;
  }
  std::printf(
      "frozen errors: %d compared, %d refused as unstable; largest "
      "difference %.3g\n",
      compared, refused, largest);
  // 3 methods x 4 eps x 15 N; the explicit two refuse the (eps, N) with
  // N eps <= 1/2: eps = 0.01 with N = 10, 20, 40 and eps = 0.001 with
  // N = 10 .. 320 (6), 9 pairs for each.
  EXPECT_EQ(compared, 162);
  EXPECT_EQ(refused, 18);
}

// The work of N steps: one right-hand side per forward Euler step, two
// per Heun-Euler step; per backward Euler step one nonlinear solve whose
// k Newton iterations take k + 1 right-hand sides (residuals) and k
// Jacobians; one sampling call when there are observation times.
TEST(SolveRelaxation, ChargesTheWorkOfEachStepAndTheSampling) {
  const std::vector<double> times = {0.0, 0.25, 1.0};
  constexpr std::int64_t kSteps = 40;
  const Solved fe = SolveA(OdeMethod::kForwardEuler, 0.1, kSteps, times);
  ASSERT_TRUE(fe.status.ok());
  EXPECT_EQ(fe.time_work.rhs_evaluations, kSteps);
  EXPECT_EQ(fe.time_work.jacobian_evaluations, 0);
  EXPECT_EQ(fe.time_work.algebra.nonlinear_solves, 0);
  const Solved he = SolveA(OdeMethod::kHeunEuler21, 0.1, kSteps, times);
  ASSERT_TRUE(he.status.ok());
  EXPECT_EQ(he.time_work.rhs_evaluations, 2 * kSteps);
  EXPECT_EQ(he.time_work.jacobian_evaluations, 0);
  EXPECT_EQ(he.time_work.algebra.nonlinear_solves, 0);
  const Solved be = SolveA(OdeMethod::kBackwardEuler, 0.1, kSteps, times);
  ASSERT_TRUE(be.status.ok());
  const AlgebraWork& algebra = be.time_work.algebra;
  EXPECT_EQ(algebra.nonlinear_solves, kSteps);
  EXPECT_EQ(algebra.failed_nonlinear_solves, 0);
  EXPECT_GE(algebra.newton_iterations, kSteps);
  EXPECT_EQ(be.time_work.rhs_evaluations, algebra.newton_iterations + kSteps);
  EXPECT_EQ(be.time_work.jacobian_evaluations, algebra.newton_iterations);
  EXPECT_EQ(algebra.residual_evaluations, be.time_work.rhs_evaluations);
  EXPECT_EQ(algebra.jacobian_evaluations, be.time_work.jacobian_evaluations);
  for (const Solved* solved : {&fe, &he, &be}) {
    EXPECT_EQ(solved->time_work.steps, kSteps);
    EXPECT_EQ(solved->time_work.failed_steps, 0);
    EXPECT_EQ(solved->time_work.rejected_steps, 0);
    EXPECT_EQ(solved->observe_work.calls, 1);
    EXPECT_EQ(solved->observe_work.samples, 3U);
    EXPECT_EQ(solved->observe_work.values_read, kSteps + 1U);
  }
  // Endpoint only: no sampling, the same endpoint bit for bit.
  const Solved endpoint_only = SolveA(OdeMethod::kHeunEuler21, 0.1, kSteps, {});
  ASSERT_TRUE(endpoint_only.status.ok());
  EXPECT_EQ(endpoint_only.observe_work.calls, 0);
  EXPECT_EQ(Bits(endpoint_only.endpoint), Bits(he.endpoint));
  EXPECT_EQ(endpoint_only.time_work.rhs_evaluations, 2 * kSteps);
}

// The backward Euler levels of the model, computed here from the closed
// form of the implicit stage (the model is linear in u):
// u_{i+1} = (u_i + dt (cos t_{i+1} / eps - sin t_{i+1})) / (1 + dt/eps),
// t_{i+1} = t_i + dt, as Solve() evaluates the stage.
std::vector<double> BackwardEulerLevels(double eps, std::int64_t n) {
  const double dt = 1.0 / static_cast<double>(n);
  std::vector<double> levels = {2.0};
  for (std::int64_t i = 0; i < n; ++i) {
    const double t = (static_cast<double>(i) / static_cast<double>(n)) + dt;
    levels.push_back(
        (levels.back() + (dt * ((std::cos(t) / eps) - std::sin(t)))) /
        (1.0 + (dt / eps)));
  }
  return levels;
}

// Newton stops at |G| <= 1e-12 (NewtonOptions' default absolute tolerance)
// on G(v) = v - u - dt f(t, v), whose derivative is 1 + dt/eps >= 1: each
// level is within 1e-12 of the closed form from the same previous level,
// and earlier differences are damped by 1/(1 + dt/eps) < 1; plus rounding.
constexpr double kNewtonLevel = 1.0e-12;
// SampleLinear()'s bound, 12 2^-53 of the larger level, rounded up.
constexpr double kSampleBound = 16.0 * 0x1p-53;

// Records the levels a solve reports to its step observer.
void RecordLevels(void* data, std::int64_t /*level*/, double /*time*/,
                  std::span<const double> state) noexcept {
  static_cast<std::vector<double>*>(data)->push_back(state[0]);
}

// At the level times t_i = i/N the samples are the levels, within the
// Newton tolerance of levels computed in the test, the first u0 and the
// last the endpoint; halfway between two levels (dyadic times, weight
// exactly 1/2), their mean within SampleLinear()'s rounding bound, the
// levels being those the step observer reports.
TEST(SolveRelaxation, SamplesAtLevelTimesAreTheLevels) {
  constexpr std::int64_t kSteps = 8;
  constexpr double kEps = 0.01;
  std::vector<double> times;
  std::vector<double> halfway_times;
  for (std::int64_t i = 0; i <= kSteps; ++i) {
    times.push_back(static_cast<double>(i) / static_cast<double>(kSteps));
    if (i < kSteps) {
      halfway_times.push_back((static_cast<double>(i) + 0.5) /
                              static_cast<double>(kSteps));
    }
  }
  const std::vector<double> levels = BackwardEulerLevels(kEps, kSteps);
  const Solved solved = SolveA(OdeMethod::kBackwardEuler, kEps, kSteps, times);
  ASSERT_TRUE(solved.status.ok());
  EXPECT_EQ(solved.samples.front(), 2.0);
  EXPECT_EQ(Bits(solved.samples.back()), Bits(solved.endpoint));
  for (std::size_t i = 0; i < levels.size(); ++i) {
    const double tolerance = (static_cast<double>(i) * kNewtonLevel) +
                             (static_cast<double>(i) * 0x1p-50);
    EXPECT_NEAR(solved.samples[i], levels[i], tolerance) << i;
  }
  RelaxationModel model;
  model.epsilon = kEps;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kBackwardEuler;
  strategy.steps = kSteps;
  HostVector at(halfway_times);
  HostVector samples(halfway_times.size(), 0.0);
  std::vector<double> observed;
  OdeContext context;
  context.sample_times = at.view();
  context.observer = OdeStepObserver{&RecordLevels, &observed};
  OdeSolution solution;
  solution.samples = samples.view();
  ASSERT_TRUE(Solve(model, strategy, context, solution).ok());
  ASSERT_EQ(observed.size(), levels.size());
  // The reported levels are the level samples checked above, all nine.
  for (std::size_t i = 0; i < observed.size(); ++i) {
    EXPECT_EQ(Bits(observed[i]), Bits(solved.samples[i])) << i;
  }
  for (std::size_t i = 0; i < halfway_times.size(); ++i) {
    // Against the closed-form levels, within their Newton tolerance.
    const double tolerance = (static_cast<double>(i + 1) * kNewtonLevel) +
                             (static_cast<double>(i + 1) * 0x1p-50);
    EXPECT_NEAR(samples.values()[i], 0.5 * (levels[i] + levels[i + 1]),
                tolerance)
        << i;
    const double mean = 0.5 * (observed[i] + observed[i + 1]);
    const double larger =
        std::fmax(std::fabs(observed[i]), std::fabs(observed[i + 1]));
    EXPECT_NEAR(samples.values()[i], mean, kSampleBound * larger) << i;
  }
}

// Exact levels: forward Euler with eps = 1, N = 1 and u0 = 2 on [0, 1]
// gives u1 = 2 + (-(2 - cos 0) - sin 0) = 1 exactly, and the samples at
// 1/4, 1/2 and 3/4 are 1.75, 1.5 and 1.25 exactly.
TEST(SolveRelaxation, SamplesBetweenExactLevelsAreExact) {
  const Solved solved =
      SolveA(OdeMethod::kForwardEuler, 1.0, 1, {0.0, 0.25, 0.5, 0.75, 1.0});
  ASSERT_TRUE(solved.status.ok());
  EXPECT_EQ(solved.endpoint, 1.0);
  const std::vector<double> expected = {2.0, 1.75, 1.5, 1.25, 1.0};
  for (std::size_t k = 0; k < expected.size(); ++k) {
    EXPECT_EQ(solved.samples[k], expected[k]) << k;
  }
}

// A step observer that counts its calls.
void CountCalls(void* data, std::int64_t /*level*/, double /*time*/,
                std::span<const double> /*state*/) noexcept {
  ++*static_cast<std::int64_t*>(data);
}

// A model, strategy or context outside its domain is refused before any
// work: nothing is written, charged or observed.
TEST(SolveRelaxation, RefusesArgumentsOutsideTheirDomain) {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  struct Case {
    const char* what;
    RelaxationModel model;
    OdeStrategy strategy;
    std::vector<double> times;
    std::size_t samples;
    MemorySpace space;
    ErrorCode code;
  };
  RelaxationModel good;
  good.epsilon = 0.1;
  OdeStrategy be;
  be.method = OdeMethod::kBackwardEuler;
  be.steps = 10;
  const auto with_model = [&](auto change) {
    RelaxationModel model = good;
    change(model);
    return model;
  };
  const auto with_steps = [&](std::int64_t steps, OdeMethod method) {
    OdeStrategy strategy = be;
    strategy.steps = steps;
    strategy.method = method;
    return strategy;
  };
  const auto with_newton = [&](std::int64_t iterations, double absolute,
                               double relative) {
    OdeStrategy strategy = be;
    strategy.newton.max_iterations = iterations;
    strategy.newton.absolute_tolerance = absolute;
    strategy.newton.relative_tolerance = relative;
    return strategy;
  };
  // An enumerator outside the enumeration is the case refused.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto no_method = static_cast<OdeMethod>(7);
  const std::vector<Case> cases = {
      {"eps NaN",
       with_model([](RelaxationModel& m) { m.epsilon = kNan; }),
       be,
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"eps 0",
       with_model([](RelaxationModel& m) { m.epsilon = 0.0; }),
       be,
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"eps < 0",
       with_model([](RelaxationModel& m) { m.epsilon = -1.0; }),
       be,
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"eps inf",
       with_model([](RelaxationModel& m) { m.epsilon = kInf; }),
       be,
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"u0 NaN",
       with_model([](RelaxationModel& m) { m.initial_value = kNan; }),
       be,
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"t1 = t0",
       with_model([](RelaxationModel& m) { m.end = 0.0; }),
       be,
       {0.0},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"t1 < t0",
       with_model([](RelaxationModel& m) { m.end = -1.0; }),
       be,
       {},
       0,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"t1 - t0 overflows",
       with_model([](RelaxationModel& m) {
         m.start = -std::numeric_limits<double>::max();
         m.end = std::numeric_limits<double>::max();
       }),
       be,
       {},
       0,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"no method",
       good,
       with_steps(10, no_method),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"N = 0",
       good,
       with_steps(0, OdeMethod::kBackwardEuler),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"N > 2^40",
       good,
       with_steps((std::int64_t{1} << 40) + 1, OdeMethod::kBackwardEuler),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"unstable",
       good,
       with_steps(5, OdeMethod::kForwardEuler),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"r = 2",
       good,
       with_steps(5, OdeMethod::kHeunEuler21),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"Newton iterations < 0",
       good,
       with_newton(-1, 1e-12, 0.0),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"Newton tolerance NaN",
       good,
       with_newton(50, kNan, 0.0),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"Newton tolerance < 0",
       good,
       with_newton(50, 1e-12, -1.0),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"Newton tolerance inf",
       good,
       with_newton(50, 1e-12, kInf),
       {0.5},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      // On [2^53, 2^53 + 2] with N = 4 the level 2^53 + 1/2 rounds to 2^53:
      // with observation times the levels must increase.
      {"levels coincide",
       with_model([](RelaxationModel& m) {
         m.start = 0x1p53;
         m.end = 0x1p53 + 2.0;
       }),
       with_steps(4, OdeMethod::kBackwardEuler),
       {0x1p53},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      // t0 + (t1 - t0) rounds above the largest double.
      {"stage time overflows",
       with_model([](RelaxationModel& m) {
         m.start = 0x1.8p971;
         m.end = std::numeric_limits<double>::max();
         m.epsilon = 1.0;
       }),
       with_steps(1, OdeMethod::kBackwardEuler),
       {},
       0,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"time NaN",
       good,
       be,
       {0.5, kNan},
       2,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"time < t0",
       good,
       be,
       {-0x1p-60},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"time > t1",
       good,
       be,
       {1.0 + 0x1p-52},
       1,
       MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {"samples short",
       good,
       be,
       {0.5, 0.75},
       1,
       MemorySpace::kHost,
       ErrorCode::kShape},
      {"samples long",
       good,
       be,
       {0.5},
       2,
       MemorySpace::kHost,
       ErrorCode::kShape},
      {"device memory",
       good,
       be,
       {0.5},
       1,
       MemorySpace::kDevice,
       ErrorCode::kMemoryAccess},
  };
  for (const Case& c : cases) {
    HostVector at(c.times);
    HostVector samples(c.samples, -7.0);
    OdeContext context;
    context.sample_times = at.view(c.space);
    std::int64_t notified = 0;
    context.observer = OdeStepObserver{&CountCalls, &notified};
    OdeSolution solution;
    solution.samples = samples.view();
    const Status status = Solve(c.model, c.strategy, context, solution);
    EXPECT_EQ(status.code(), c.code) << c.what << ": " << status.message();
    ExpectUnchanged(OdeSolution{}, solution, c.what);
    EXPECT_EQ(notified, 0) << c.what;
    for (const double sample : samples.values()) {
      EXPECT_EQ(sample, -7.0) << c.what;
    }
  }
}

// The order observed between two step counts (2 for a halving), within
// the departure from the asymptotic regime at N = 200.
constexpr double kOrderTolerance = 0.05;

// The interval and initial value are the model's: on [1, 3] from
// u0 = -1, backward Euler converges at first order to the exact endpoint.
TEST(SolveRelaxation, SolvesOnTheModelInterval) {
  RelaxationModel model;
  model.epsilon = 0.5;
  model.initial_value = -1.0;
  model.start = 1.0;
  model.end = 3.0;
  // u = cos t + (u0 - cos t0) e^{-(t - t0)/eps} solves the model:
  // u' = -sin t - (u - cos t)/eps.
  const double exact =
      std::cos(3.0) + ((-1.0 - std::cos(1.0)) * std::exp(-2.0 / 0.5));
  std::vector<double> errors;
  for (const std::int64_t n : {200, 400}) {
    OdeStrategy strategy;
    strategy.method = OdeMethod::kBackwardEuler;
    strategy.steps = n;
    OdeSolution solution;
    ASSERT_TRUE(Solve(model, strategy, OdeContext{}, solution).ok());
    errors.push_back(std::fabs(solution.endpoint - exact));
  }
  ASSERT_TRUE(std::isfinite(errors[0]) && errors[0] > 0.0);
  ASSERT_TRUE(std::isfinite(errors[1]) && errors[1] > 0.0);
  EXPECT_NEAR(std::log2(errors[0] / errors[1]), 1.0, kOrderTolerance);
}

// Without observation times the levels need not be distinct: the solve of
// "levels coincide" above runs.
TEST(SolveRelaxation, CoincidingLevelsWithoutObservationTimesRun) {
  RelaxationModel model;
  model.epsilon = 1.0;
  model.start = 0x1p53;
  model.end = 0x1p53 + 2.0;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kBackwardEuler;
  strategy.steps = 4;
  OdeSolution solution;
  ASSERT_TRUE(Solve(model, strategy, OdeContext{}, solution).ok());
  EXPECT_TRUE(std::isfinite(solution.endpoint));
  EXPECT_EQ(solution.time_work.steps, 4);
}

// An explicit method ignores the Newton control: an iteration limit the
// Newton workspace could not hold does not stop it.
TEST(SolveRelaxation, ExplicitMethodsIgnoreTheNewtonControl) {
  RelaxationModel model;
  model.epsilon = 1.0;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kForwardEuler;
  strategy.steps = 10;
  strategy.newton.max_iterations = std::numeric_limits<std::int64_t>::max();
  OdeSolution solution;
  ASSERT_TRUE(Solve(model, strategy, OdeContext{}, solution).ok());
  EXPECT_EQ(solution.time_work.rhs_evaluations, 10);
}

// Samples over the observation times or over the solution itself are
// refused before any work.
TEST(SolveRelaxation, RefusesSamplesSharingMemory) {
  RelaxationModel model;
  model.epsilon = 0.1;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kBackwardEuler;
  strategy.steps = 10;
  std::int64_t notified = 0;
  {
    HostVector times(std::vector<double>{0.25, 0.5});
    OdeContext context;
    context.sample_times = times.view();
    context.observer = OdeStepObserver{&CountCalls, &notified};
    OdeSolution solution;
    solution.samples = times.view();
    const OdeSolution before = solution;
    EXPECT_EQ(Solve(model, strategy, context, solution).code(),
              ErrorCode::kInvalidArgument);
    ExpectUnchanged(before, solution, "samples over the times");
    EXPECT_EQ(times.values()[0], 0.25);
    EXPECT_EQ(times.values()[1], 0.5);
  }
  {
    HostVector times(std::vector<double>{0.5});
    OdeContext context;
    context.sample_times = times.view();
    context.observer = OdeStepObserver{&CountCalls, &notified};
    OdeSolution solution;
    solution.samples =
        *MakeArrayView(View<double>(&solution.endpoint, 1, MemorySpace::kHost),
                       *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
    const OdeSolution before = solution;
    EXPECT_EQ(Solve(model, strategy, context, solution).code(),
              ErrorCode::kInvalidArgument);
    ExpectUnchanged(before, solution, "samples over the endpoint");
    EXPECT_TRUE(std::isnan(solution.endpoint));
  }
  EXPECT_EQ(notified, 0);
}

// Work that could overflow a counter of the solution is refused before
// any work: N B against each TimeWork counter (B = 2 explicit, m + 1 for
// backward Euler), N + 1 reads and the samples against ObserveWork.
TEST(SolveRelaxation, RefusesWorkThatCouldOverflow) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::uint64_t kMaxCount = std::numeric_limits<std::uint64_t>::max();
  RelaxationModel model;
  model.epsilon = 1.0;
  HostVector times(std::vector<double>{0.5});
  OdeContext context;
  context.sample_times = times.view();
  std::int64_t notified = 0;
  context.observer = OdeStepObserver{&CountCalls, &notified};
  const auto solve = [&](OdeMethod method, std::int64_t steps,
                         std::int64_t iterations, auto preload) {
    OdeStrategy strategy;
    strategy.method = method;
    strategy.steps = steps;
    strategy.newton.max_iterations = iterations;
    HostVector samples(1, -7.0);
    OdeSolution solution;
    solution.samples = samples.view();
    preload(solution);
    const OdeSolution before = solution;
    const Status status = Solve(model, strategy, context, solution);
    if (status.code() == ErrorCode::kOverflow) {
      ExpectUnchanged(before, solution, "overflow");
      EXPECT_EQ(samples.values()[0], -7.0);
    }
    return status.code();
  };
  // Heun-Euler: 2 N right-hand sides.
  EXPECT_EQ(
      solve(OdeMethod::kHeunEuler21, 10, 50,
            [](OdeSolution& s) { s.time_work.rhs_evaluations = kMax - 19; }),
      ErrorCode::kOverflow);
  EXPECT_EQ(
      solve(OdeMethod::kHeunEuler21, 10, 50,
            [](OdeSolution& s) { s.time_work.rhs_evaluations = kMax - 20; }),
      ErrorCode::kOk);
  // Backward Euler with m = 50: 51 N.
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) { s.time_work.steps = kMax - 509; }),
            ErrorCode::kOverflow);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) {
                    s.time_work.algebra.newton_iterations = kMax - 509;
                  }),
            ErrorCode::kOverflow);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) { s.time_work.steps = kMax - 510; }),
            ErrorCode::kOk);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) {
                    s.time_work.algebra.newton_iterations = kMax - 510;
                  }),
            ErrorCode::kOk);
  // N (m + 1) itself overflows.
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 4, kMax / 2, [](OdeSolution&) {}),
            ErrorCode::kOverflow);
  // The sampling: N + 1 = 11 values read, one sample, one call.
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) {
                    s.observe_work.values_read = kMaxCount - 10;
                  }),
            ErrorCode::kOverflow);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) { s.observe_work.samples = kMaxCount; }),
            ErrorCode::kOverflow);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) { s.observe_work.calls = kMaxCount; }),
            ErrorCode::kOverflow);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) {
                    s.observe_work.values_read = kMaxCount - 11;
                  }),
            ErrorCode::kOk);
  EXPECT_EQ(
      solve(OdeMethod::kBackwardEuler, 10, 50,
            [](OdeSolution& s) { s.observe_work.samples = kMaxCount - 1; }),
      ErrorCode::kOk);
  EXPECT_EQ(solve(OdeMethod::kBackwardEuler, 10, 50,
                  [](OdeSolution& s) { s.observe_work.calls = kMaxCount - 1; }),
            ErrorCode::kOk);
  // The six solves that ran observed 11 levels each; the refusals none.
  EXPECT_EQ(notified, 6 * 11);
}

}  // namespace
}  // namespace imce
