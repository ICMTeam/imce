// SPDX-License-Identifier: Apache-2.0
// The step observer of Solve() (ADR 0013, R11): with the observer on and
// off the samples, the endpoint and the work are bitwise equal, for every
// method on the frozen steps of benchmark A; the observer sees the levels
// 0..N in order, at the level times, with the states the levels hold.
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"
#include "ode_test_util.h"

namespace imce {
namespace {

using ode_test::Bits;
using ode_test::HostVector;

struct Event {
  std::int64_t level;
  double time;
  double state;
};

void Record(void* data, std::int64_t level, double time,
            std::span<const double> state) noexcept {
  auto* const events = static_cast<std::vector<Event>*>(data);
  events->push_back(Event{level, time, state.size() == 1 ? state[0] : -1.0});
}

// An observer that writes through the only pointer it is given, its own
// data, and reads back nothing: it cannot reach the solve.
void Scribble(void* data, std::int64_t /*level*/, double /*time*/,
              std::span<const double> state) noexcept {
  auto* const sink = static_cast<double*>(data);
  *sink += state[0];
}

struct Solved {
  Status status;
  std::vector<double> samples;
  double endpoint;
  TimeWork time_work;
  ObserveWork observe_work;
};

Solved SolveWith(OdeMethod method, double eps, std::int64_t n,
                 const std::vector<double>& times, OdeStepObserver observer) {
  RelaxationModel model;
  model.epsilon = eps;
  OdeStrategy strategy;
  strategy.method = method;
  strategy.steps = n;
  HostVector at(times);
  HostVector samples(times.size(), 0.0);
  OdeContext context;
  context.sample_times = at.view();
  context.observer = observer;
  OdeSolution solution;
  solution.samples = samples.view();
  Solved run{Solve(model, strategy, context, solution),
             {},
             solution.endpoint,
             solution.time_work,
             solution.observe_work};
  run.samples = samples.values();
  return run;
}

void ExpectBitwiseEqual(const Solved& off, const Solved& on) {
  EXPECT_EQ(off.status.code(), on.status.code());
  EXPECT_EQ(Bits(off.endpoint), Bits(on.endpoint));
  ASSERT_EQ(off.samples.size(), on.samples.size());
  for (std::size_t k = 0; k < off.samples.size(); ++k) {
    EXPECT_EQ(Bits(off.samples[k]), Bits(on.samples[k])) << k;
  }
  EXPECT_EQ(std::memcmp(&off.time_work, &on.time_work, sizeof(TimeWork)), 0);
  EXPECT_EQ(
      std::memcmp(&off.observe_work, &on.observe_work, sizeof(ObserveWork)), 0);
}

// A3 on every stable (method, eps, N) of the frozen ladder up to N = 10240
// (the larger N repeat the same loop), with the frozen observation times.
TEST(StepObserver, OnAndOffGiveBitwiseEqualResults) {
  const Json expected =
      ode_test::ReadJson("benchmarks/references/A/expected.json");
  int compared = 0;
  for (const char* eps_text : {"1", "0.1", "0.01", "0.001"}) {
    const std::vector<double> times =
        ode_test::ObservationTimes(expected, eps_text);
    const double eps = std::stod(eps_text);
    for (const OdeMethod method :
         {OdeMethod::kForwardEuler, OdeMethod::kBackwardEuler,
          OdeMethod::kHeunEuler21}) {
      for (std::int64_t n = 10; n <= 10240; n *= 2) {
        const Solved off = SolveWith(method, eps, n, times, OdeStepObserver{});
        std::vector<Event> events;
        const Solved on =
            SolveWith(method, eps, n, times, OdeStepObserver{&Record, &events});
        double sink = 0.0;
        const Solved scribbled =
            SolveWith(method, eps, n, times, OdeStepObserver{&Scribble, &sink});
        ExpectBitwiseEqual(off, on);
        ExpectBitwiseEqual(off, scribbled);
        if (!off.status.ok()) {
          // Refused before any step: the observer is not called.
          EXPECT_TRUE(events.empty());
          continue;
        }
        ++compared;
        // The levels 0..N in order, at t_i, ending at the endpoint.
        ASSERT_EQ(static_cast<std::int64_t>(events.size()), n + 1);
        for (std::int64_t i = 0; i <= n; ++i) {
          const Event& event = events[static_cast<std::size_t>(i)];
          EXPECT_EQ(event.level, i);
          const double t =
              i == n
                  ? 1.0
                  : 0.0 + ((static_cast<double>(i) / static_cast<double>(n)) *
                           1.0);
          EXPECT_EQ(Bits(event.time), Bits(t));
        }
        EXPECT_EQ(events.front().state, 2.0);
        EXPECT_EQ(Bits(events.back().state), Bits(off.endpoint));
      }
    }
  }
  EXPECT_GT(compared, 100);
}

// Without observation times the observer still sees every level, and the
// endpoint is the one with observation times.
TEST(StepObserver, SeesTheLevelsWithoutObservationTimes) {
  std::vector<Event> events;
  const Solved on = SolveWith(OdeMethod::kBackwardEuler, 0.01, 16, {},
                              OdeStepObserver{&Record, &events});
  const Solved off =
      SolveWith(OdeMethod::kBackwardEuler, 0.01, 16, {0.5}, OdeStepObserver{});
  ASSERT_TRUE(on.status.ok());
  ASSERT_EQ(events.size(), 17U);
  EXPECT_EQ(Bits(events.back().state), Bits(off.endpoint));
  EXPECT_EQ(Bits(on.endpoint), Bits(off.endpoint));
  // A level in the middle is the level the samples interpolate: at
  // t_8 = 1/2 the sample is that level.
  EXPECT_EQ(Bits(events[8].state), Bits(off.samples[0]));
}

}  // namespace
}  // namespace imce
