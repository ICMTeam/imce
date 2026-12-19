// SPDX-License-Identifier: Apache-2.0
// Whole-request accounting (acceptance A1): selection, the solves of every
// attempt (the retry's included), the estimates and the assessment are
// charged, and a binding clock stops the request within its budget.
//
// The clock is a TickingClock (run_test_util.h): each reading advances it by
// one tick, and engine.run reads it once per event, so the times and the
// budget decisions are exact. The work charged is compared with solves made
// here with Solve() of solvers.ode and weighted here with the frozen weights
// read from ode_rule.json. The expected events of a binding budget are
// derived here from the rules of run.h: the budget is checked at the safe
// points (request_started, selected, attempt_started, solved with N steps,
// retry_scheduled), and the retry starts only if its predicted time fits.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "run_test_util.h"

namespace imce {
namespace {

using internal_engine_run_test::Case;
using internal_engine_run_test::ExpectSameWork;
using internal_engine_run_test::FrozenWeights;
using internal_engine_run_test::KindsOf;
using internal_engine_run_test::kTick;
using internal_engine_run_test::ObservationSet;
using internal_engine_run_test::OdeCards;
using internal_engine_run_test::Recorder;
using internal_engine_run_test::RequestOf;
using internal_engine_run_test::RetryCase;
using internal_engine_run_test::SameEvent;
using internal_engine_run_test::SolveHere;
using internal_engine_run_test::Sum;
using internal_engine_run_test::TickingClock;
using internal_engine_run_test::Weighted;

using K = RunEventKind;

Nanoseconds Phase(const OdeRunResult& result, RunPhase phase) {
  return result.charges.phase_time[static_cast<std::size_t>(phase)];
}

Nanoseconds PhaseSum(const OdeRunResult& result) {
  Nanoseconds sum{0};
  for (const Nanoseconds time : result.charges.phase_time) {
    sum += time;
  }
  return sum;
}

// The solves of the record's events, made here and summed.
OdeWorkCounts SolvedHere(const OdeRunResult& result, const Case& c) {
  OdeWorkCounts sum;
  for (const RunEvent& event : result.events) {
    if (event.kind == K::kSolved) {
      const auto made = SolveHere(result.attempts.at(event.attempt).card, c.eps,
                                  event.steps, c.times);
      EXPECT_TRUE(made.ok);
      sum = Sum(sum, made.work);
    }
  }
  return sum;
}

TEST(Charges, EveryPhaseOfARetryingRequest) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok()) << result.status().message();
  ASSERT_EQ(result->retry, RetryDecision::kRetried);
  ASSERT_EQ(result->attempts.size(), 2U);
  const std::vector<RunEventKind> kinds{
      K::kRequestStarted, K::kSelected,  K::kAttemptStarted, K::kSolved,
      K::kSolved,         K::kEstimated, K::kRetryScheduled, K::kAttemptStarted,
      K::kSolved,         K::kSolved,    K::kEstimated,      K::kAssessed};
  ASSERT_EQ(KindsOf(result->events), kinds);
  for (std::size_t i = 0; i < result->events.size(); ++i) {
    EXPECT_EQ(result->events[i].sequence, i);
    EXPECT_EQ(result->events[i].elapsed, static_cast<std::int64_t>(i) * kTick);
    EXPECT_EQ(result->events[i].attempt, i < 6 ? 0U : 1U);
  }
  // One reading per event and no other.
  EXPECT_EQ(clock.readings(), 12);
  const std::uint64_t n0 = result->attempts[0].coarse_steps;
  const std::uint64_t n1 = result->attempts[1].coarse_steps;
  EXPECT_EQ(result->events[3].steps, n0);
  EXPECT_EQ(result->events[4].steps, 2 * n0);
  EXPECT_EQ(result->events[8].steps, n1);
  EXPECT_EQ(result->events[9].steps, 2 * n1);
  // Each interval is charged to the phase of the later event: selection 1,
  // estimation 4 (two solves with N steps, two estimates), the delivered
  // solves 2, control 3 (two attempt starts and the retry), assessment 1.
  EXPECT_EQ(Phase(*result, RunPhase::kSelection), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kEstimation), 4 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kSolve), 2 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kControl), 3 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kAssessment), 1 * kTick);
  EXPECT_EQ(result->charges.wall_time, 11 * kTick);
  EXPECT_EQ(PhaseSum(*result), result->charges.wall_time);
  EXPECT_EQ(result->attempts[0].time, 3 * kTick);
  EXPECT_EQ(result->attempts[1].time, 3 * kTick);
  // The work: all four solves (the retry's included), equal to the solves
  // made here, and its weight with the frozen weights.
  const OdeWorkCounts here = SolvedHere(*result, c);
  ExpectSameWork(result->charges.solve_work, here);
  ExpectSameWork(
      result->charges.solve_work,
      Sum(Sum(result->attempts[0].coarse_work.value_or(OdeWorkCounts{}),
              result->attempts[0].fine_work.value_or(OdeWorkCounts{})),
          Sum(result->attempts[1].coarse_work.value_or(OdeWorkCounts{}),
              result->attempts[1].fine_work.value_or(OdeWorkCounts{}))));
  EXPECT_EQ(result->charges.weighted_work, Weighted(here, FrozenWeights()));
  // The estimates: two observations and one assessment per target and
  // attempt, one value per endpoint observation.
  EXPECT_EQ(result->charges.estimate_work.observations, 4U);
  EXPECT_EQ(result->charges.estimate_work.observed_values, 4U);
  EXPECT_EQ(result->charges.estimate_work.assessments, 2U);
  EXPECT_EQ(result->charges.estimate_work.unavailable, 0U);
  EXPECT_EQ(result->attempts[1].estimate_work.observations, 2U);
  // Memory is measured.
  EXPECT_TRUE(result->charges.peak_memory.measured());
  EXPECT_GT(result->charges.peak_memory.bytes(), 0U);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
}

TEST(Charges, EveryPhaseOfAJointRequestWithoutRetry) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c;
  c.eps = 0.01;
  c.times = ObservationSet("0.01");
  c.targets = {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kSampledMax, 1e-2}};
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok()) << result.status().message();
  ASSERT_EQ(KindsOf(result->events),
            (std::vector<RunEventKind>{
                K::kRequestStarted, K::kSelected, K::kAttemptStarted,
                K::kSolved, K::kSolved, K::kEstimated, K::kAssessed}));
  EXPECT_EQ(result->retry, RetryDecision::kNotNeeded);
  EXPECT_EQ(Phase(*result, RunPhase::kSelection), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kEstimation), 2 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kSolve), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kControl), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kAssessment), 1 * kTick);
  EXPECT_EQ(result->charges.wall_time, 6 * kTick);
  EXPECT_EQ(PhaseSum(*result), result->charges.wall_time);
  // Two targets estimated from one pair of solves: each solve once.
  const OdeWorkCounts here = SolvedHere(*result, c);
  ExpectSameWork(result->charges.solve_work, here);
  EXPECT_EQ(result->charges.weighted_work, Weighted(here, FrozenWeights()));
  EXPECT_EQ(result->charges.estimate_work.observations, 4U);
  EXPECT_EQ(result->charges.estimate_work.observed_values,
            2U * (1U + c.times.size()));
  EXPECT_EQ(result->charges.estimate_work.assessments, 2U);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
}

// The events a binding budget of `limit` gives, derived here from run.h for
// the retrying request: `full` is its run with an ample budget and
// `predicted` the retry's predicted time.
std::vector<RunEventKind> ExpectedUnder(const std::vector<RunEvent>& full,
                                        Nanoseconds limit,
                                        Nanoseconds predicted, bool& stopped) {
  const std::uint64_t n0 = full[2].steps;
  const std::uint64_t n1 = full[7].steps;
  std::vector<RunEventKind> kinds;
  stopped = false;
  for (std::size_t i = 0; i + 1 < full.size(); ++i) {
    const RunEvent& event = full[i];
    if (event.kind == K::kRetryScheduled && !(5 * kTick + predicted <= limit)) {
      break;  // the retry does not fit: assessed next
    }
    kinds.push_back(event.kind);
    const bool safe =
        event.kind == K::kRequestStarted || event.kind == K::kSelected ||
        event.kind == K::kAttemptStarted || event.kind == K::kRetryScheduled ||
        (event.kind == K::kSolved &&
         event.steps == (event.attempt == 0 ? n0 : n1));
    if (safe && event.elapsed >= limit) {
      kinds.push_back(K::kStopped);
      stopped = true;
      break;
    }
  }
  kinds.push_back(K::kAssessed);
  return kinds;
}

TEST(Charges, BindingClockStopsWithinBudget) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  std::vector<RunEvent> full;
  Nanoseconds predicted{0};
  {
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> ample = RunOde(cards, RequestOf(c), control);
    ASSERT_TRUE(ample.ok());
    ASSERT_EQ(ample->retry, RetryDecision::kRetried);
    full = ample->events;
    predicted = ample->retry_predicted_time.value_or(Nanoseconds(-1));
  }
  int stops = 0;
  // Budgets of 0.5 to 12.5 ticks in half ticks.
  for (int half = 1; half <= 25; ++half) {
    const Nanoseconds limit = half * kTick / 2;
    SCOPED_TRACE("budget " + std::to_string(limit.count()) + " ns");
    bool stopped = false;
    const std::vector<RunEventKind> expected =
        ExpectedUnder(full, limit, predicted, stopped);
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> result = RunOde(
        cards, RequestOf(c, static_cast<double>(limit.count()) / 1e9), control);
    ASSERT_TRUE(result.ok()) << result.status().message();
    EXPECT_EQ(KindsOf(result->events), expected);
    // No solve starts at a safe point at or past the budget: every solve
    // with N steps follows an attempt_started before the budget, and every
    // solve with 2N steps a solve with N steps before it.
    for (std::size_t i = 1; i < result->events.size(); ++i) {
      if (result->events[i].kind == K::kSolved) {
        EXPECT_LT(result->events[i - 1].elapsed, limit);
      }
    }
    EXPECT_EQ(PhaseSum(*result), result->charges.wall_time);
    // The measured time at the start of the assessment.
    const Nanoseconds measured =
        result->events[result->events.size() - 2].elapsed;
    if (stopped) {
      ++stops;
      EXPECT_EQ(result->state, RunState::kStoppedByBudget);
      EXPECT_EQ(result->verdict.outcome, Outcome::kBudgetExceeded);
      // The stop comes at the first safe point at or past the budget: the
      // event before `stopped` is at most one tick past it, or two after a
      // solve with 2N steps and the estimate, which are not safe points.
      EXPECT_LE(result->events[result->events.size() - 3].elapsed,
                limit + 2 * kTick);
    } else if (measured > limit) {
      EXPECT_EQ(result->verdict.outcome, Outcome::kBudgetExceeded);
    } else {
      EXPECT_NE(result->verdict.outcome, Outcome::kBudgetExceeded);
    }
    ExpectSameWork(result->charges.solve_work, SolvedHere(*result, c));
  }
  EXPECT_GT(stops, 0);
}

TEST(Charges, TheSinkChangesNoNumber) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  Recorder recorder;
  OdeRunResult with;
  OdeRunResult without;
  for (const bool sink : {true, false}) {
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    if (sink) {
      control.sink = recorder.sink();
    }
    Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
    ASSERT_TRUE(result.ok());
    (sink ? with : without) = std::move(result).value();
  }
  ASSERT_EQ(with.events.size(), without.events.size());
  ASSERT_EQ(recorder.events.size(), with.events.size());
  for (std::size_t i = 0; i < with.events.size(); ++i) {
    EXPECT_TRUE(SameEvent(with.events[i], without.events[i]));
    EXPECT_TRUE(SameEvent(recorder.events[i], with.events[i]));
  }
  ASSERT_EQ(with.attempts.size(), without.attempts.size());
  for (std::size_t a = 0; a < with.attempts.size(); ++a) {
    EXPECT_EQ(with.attempts[a].coarse_steps, without.attempts[a].coarse_steps);
    EXPECT_EQ(with.attempts[a].endpoint, without.attempts[a].endpoint);
    EXPECT_EQ(with.attempts[a].estimates.front().assessment.estimate(),
              without.attempts[a].estimates.front().assessment.estimate());
  }
  EXPECT_EQ(with.verdict.outcome, without.verdict.outcome);
  EXPECT_EQ(with.charges.phase_time, without.charges.phase_time);
  ExpectSameWork(with.charges.solve_work, without.charges.solve_work);
  EXPECT_EQ(with.charges.weighted_work, without.charges.weighted_work);
}

TEST(Charges, InfeasibleRunsNoSolve) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c;
  c.times = ObservationSet("1");
  c.targets = {{SelectQoi::kEndpoint, 1e-300}};
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(KindsOf(result->events),
            (std::vector<RunEventKind>{K::kRequestStarted, K::kSelected,
                                       K::kAssessed}));
  EXPECT_EQ(result->state, RunState::kInfeasible);
  EXPECT_EQ(result->verdict.outcome, Outcome::kInfeasible);
  EXPECT_TRUE(result->attempts.empty());
  EXPECT_EQ(result->charges.solve_work.steps, 0U);
  EXPECT_EQ(Phase(*result, RunPhase::kSelection), kTick);
  EXPECT_EQ(PhaseSum(*result), 2 * kTick);
}

TEST(Charges, Refusals) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  struct Bad {
    const char* what;
    double seconds;
    std::uint64_t memory;
    bool no_times;
    bool no_devices;
  };
  const Bad bad[] = {
      {"zero time", 0.0, 1, false, false},
      {"negative time", -1.0, 1, false, false},
      {"NaN time", std::nan(""), 1, false, false},
      {"infinite time", std::numeric_limits<double>::infinity(), 1, false,
       false},
      {"zero memory", 1.0, 0, false, false},
      {"sampled_max without times", 1.0, 1, true, false},
  };
  for (const Bad& b : bad) {
    SCOPED_TRACE(b.what);
    Case changed = c;
    if (b.no_times) {
      changed.targets = {{SelectQoi::kSampledMax, 1e-2}};
      changed.times.clear();
    }
    OdeRunRequest request = RequestOf(changed, b.seconds);
    request.budget.memory_bytes = b.memory;
    Recorder recorder;
    RunControl control;
    control.sink = recorder.sink();
    const Result<OdeRunResult> result = RunOde(cards, request, control);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_TRUE(recorder.events.empty());
  }
  // A request the selection refuses (no device): refused after
  // request_started.
  OdeRunRequest request = RequestOf(c);
  request.devices = {};
  Recorder recorder;
  RunControl control;
  control.sink = recorder.sink();
  const Result<OdeRunResult> result = RunOde(cards, request, control);
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(recorder.events.size(), 1U);
  EXPECT_EQ(recorder.events[0].kind, K::kRequestStarted);
}

}  // namespace
}  // namespace imce
