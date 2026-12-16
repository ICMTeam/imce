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
#include <limits>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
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

// Every frozen error: the stable cases within the rounding budget plus
// 1e-9 relative of the frozen error, the unstable ones refused.
TEST(SolveRelaxation, ReproducesEveryFrozenErrorOfBenchmarkA) {
  const Json expected =
      ode_test::ReadJson("benchmarks/references/A/expected.json");
  const Json& errors = Member(expected, "errors");
  ASSERT_EQ(errors.size(), 180U);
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
    if (DescribeOdeMethod(method).is_explicit && !(r < 2.0)) {
      EXPECT_EQ(solved.status.code(), ErrorCode::kInvalidArgument)
          << method_id << " eps=" << eps_text << " N=" << n;
      EXPECT_EQ(solved.time_work.steps, 0);
      EXPECT_EQ(solved.time_work.rhs_evaluations, 0);
      EXPECT_EQ(solved.observe_work.calls, 0);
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
  EXPECT_EQ(compared + refused, 180);
  // 3 methods x 4 eps x 15 N; forward Euler and Heun-Euler refuse the
  // same (eps, N) pairs, those with N eps <= 1/2.
  EXPECT_EQ(refused % 2, 0);
  EXPECT_GT(refused, 0);
}

// The work of N steps: one right-hand side per forward Euler step, two
// per Heun-Euler step, one nonlinear solve per backward Euler step with
// one right-hand side and one Jacobian per residual and Jacobian of the
// Newton iteration; one sampling call when there are observation times.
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
  const Solved be = SolveA(OdeMethod::kBackwardEuler, 0.1, kSteps, times);
  ASSERT_TRUE(be.status.ok());
  EXPECT_EQ(be.time_work.algebra.nonlinear_solves, kSteps);
  EXPECT_EQ(be.time_work.algebra.failed_nonlinear_solves, 0);
  EXPECT_EQ(be.time_work.rhs_evaluations,
            be.time_work.algebra.residual_evaluations);
  EXPECT_EQ(be.time_work.jacobian_evaluations,
            be.time_work.algebra.jacobian_evaluations);
  EXPECT_GE(be.time_work.algebra.newton_iterations, kSteps);
  for (const Solved* solved : {&fe, &he, &be}) {
    EXPECT_EQ(solved->time_work.steps, kSteps);
    EXPECT_EQ(solved->observe_work.calls, 1);
    EXPECT_EQ(solved->observe_work.samples, 3);
  }
  // Endpoint only: no sampling, the same endpoint bit for bit.
  const Solved endpoint_only = SolveA(OdeMethod::kHeunEuler21, 0.1, kSteps, {});
  ASSERT_TRUE(endpoint_only.status.ok());
  EXPECT_EQ(endpoint_only.observe_work.calls, 0);
  EXPECT_EQ(Bits(endpoint_only.endpoint), Bits(he.endpoint));
  EXPECT_EQ(endpoint_only.time_work.rhs_evaluations, 2 * kSteps);
}

// At the level times t_i = i/N the samples are the levels; the last is
// the endpoint.
TEST(SolveRelaxation, SamplesAtLevelTimesAreTheLevels) {
  constexpr std::int64_t kSteps = 8;
  std::vector<double> times;
  for (std::int64_t i = 0; i <= kSteps; ++i) {
    times.push_back(static_cast<double>(i) / static_cast<double>(kSteps));
  }
  const Solved solved = SolveA(OdeMethod::kBackwardEuler, 0.01, kSteps, times);
  ASSERT_TRUE(solved.status.ok());
  EXPECT_EQ(solved.samples.front(), 2.0);
  EXPECT_EQ(Bits(solved.samples.back()), Bits(solved.endpoint));
  // Halfway between two levels: their mean, within the SampleLinear()
  // bound (a few units of the larger level).
  const Solved halfway =
      SolveA(OdeMethod::kBackwardEuler, 0.01, kSteps, {0.0625});
  ASSERT_TRUE(halfway.status.ok());
  const double mean = 0.5 * (solved.samples[0] + solved.samples[1]);
  EXPECT_NEAR(halfway.samples[0], mean, 16.0 * std::ldexp(mean, -52));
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
    EXPECT_TRUE(std::isnan(solution.endpoint)) << c.what;
    EXPECT_EQ(solution.time_work.steps, 0) << c.what;
    EXPECT_EQ(solution.time_work.rhs_evaluations, 0) << c.what;
    EXPECT_EQ(solution.time_work.failed_steps, 0) << c.what;
    EXPECT_EQ(solution.observe_work.calls, 0) << c.what;
    EXPECT_EQ(notified, 0) << c.what;
    for (const double sample : samples.values()) {
      EXPECT_EQ(sample, -7.0) << c.what;
    }
  }
}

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
  double previous = 0.0;
  for (const std::int64_t n : {200, 400}) {
    OdeStrategy strategy;
    strategy.method = OdeMethod::kBackwardEuler;
    strategy.steps = n;
    OdeSolution solution;
    ASSERT_TRUE(Solve(model, strategy, OdeContext{}, solution).ok());
    const double error = std::fabs(solution.endpoint - exact);
    if (previous > 0.0) {
      EXPECT_NEAR(std::log2(previous / error), 1.0, 0.05);
    }
    previous = error;
  }
}

}  // namespace
}  // namespace imce
