// SPDX-License-Identifier: Apache-2.0
// Whole-request accounting (acceptance A1): selection, the solves of every
// attempt (the retry's included), the estimates and the assessment are
// charged, and a binding clock stops the request within its budget.
//
// The accounting tests use a TickingClock (run_test_util.h): each reading
// advances it by one tick and engine.run reads it once per event, so the
// phase times are exact. The binding budget uses a WorkClock: one
// microsecond per step of every solve and nothing else, so the time of each
// solve is known here. The work charged is compared with solves made here
// with Solve() of solvers.ode and weighted here with the frozen weights read
// from ode_rule.json; the events and verdicts expected under each budget are
// derived here from the rules of run.h.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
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
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/step.h"
#include "run_test_util.h"

namespace imce {
namespace {

using internal_engine_run_test::Case;
using internal_engine_run_test::Direct;
using internal_engine_run_test::ExpectSameObserveWork;
using internal_engine_run_test::ExpectSameTimeWork;
using internal_engine_run_test::ExpectSameWork;
using internal_engine_run_test::FrozenWeights;
using internal_engine_run_test::KindsOf;
using internal_engine_run_test::kPerStep;
using internal_engine_run_test::kTick;
using internal_engine_run_test::ObservationSet;
using internal_engine_run_test::OdeCards;
using internal_engine_run_test::Recorder;
using internal_engine_run_test::RequestOf;
using internal_engine_run_test::RetryCase;
using internal_engine_run_test::SameEvent;
using internal_engine_run_test::Scaled;
using internal_engine_run_test::SolveHere;
using internal_engine_run_test::Sum;
using internal_engine_run_test::SumObserve;
using internal_engine_run_test::SumTime;
using internal_engine_run_test::TickingClock;
using internal_engine_run_test::Weighted;
using internal_engine_run_test::WorkClock;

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

// The solves a run made, made here.
std::vector<Direct> Solves(const Case& c, std::string_view card,
                           std::span<const std::uint64_t> steps) {
  // engine.run samples only for a sampled_max target.
  bool sampled = false;
  for (const SelectTarget& target : c.targets) {
    sampled = sampled || target.qoi == SelectQoi::kSampledMax;
  }
  const std::vector<double> times = sampled ? c.times : std::vector<double>();
  std::vector<Direct> made;
  for (const std::uint64_t n : steps) {
    made.push_back(SolveHere(card, c.eps, n, times));
    EXPECT_TRUE(made.back().ok);
  }
  return made;
}

// The record charges exactly the work of the solves made here.
void ExpectCharged(const OdeRunResult& result,
                   const std::vector<Direct>& solves) {
  OdeWorkCounts counts;
  TimeWork time;
  ObserveWork observe;
  for (const Direct& solve : solves) {
    counts = Sum(counts, solve.work);
    time = SumTime(time, solve.time_work);
    observe = SumObserve(observe, solve.observe_work);
  }
  ExpectSameWork(result.charges.solve_work, counts);
  ExpectSameTimeWork(result.charges.time_work, time);
  ExpectSameObserveWork(result.charges.observe_work, observe);
  EXPECT_EQ(result.charges.weighted_work, Weighted(counts, FrozenWeights()));
}

TEST(Charges, EveryPhaseOfARetryingRequest) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok()) << result.status().message();
  // Forward Euler, N = 10, then the retry with N' = 20 (the first estimate
  // misses; Retry.AtMostOneOnEveryCandidate derives N').
  const std::vector<RunEventKind> kinds{
      K::kRequestStarted, K::kSelected,  K::kAttemptStarted, K::kSolved,
      K::kSolved,         K::kEstimated, K::kRetryScheduled, K::kAttemptStarted,
      K::kSolved,         K::kSolved,    K::kEstimated,      K::kAssessed};
  const std::vector<std::uint64_t> steps{0,  0,  10, 10, 20, 0,
                                         20, 20, 20, 40, 0,  0};
  ASSERT_EQ(KindsOf(result->events), kinds);
  for (std::size_t i = 0; i < kinds.size(); ++i) {
    EXPECT_EQ(result->events[i].sequence, i);
    EXPECT_EQ(result->events[i].elapsed, static_cast<std::int64_t>(i) * kTick);
    EXPECT_EQ(result->events[i].attempt, i < 6 ? 0U : 1U);
    EXPECT_EQ(result->events[i].steps, steps[i]);
  }
  // One reading per event and no other.
  EXPECT_EQ(clock.readings(), 12);
  ASSERT_EQ(result->attempts.size(), 2U);
  EXPECT_EQ(result->retry, RetryDecision::kScheduled);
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
  // The work: all four solves (the retry's included), every counter.
  const std::uint64_t solved[] = {10, 20, 20, 40};
  ExpectCharged(*result, Solves(c, "ode.forward_euler", solved));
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
  const std::vector<RunEventKind> kinds{
      K::kRequestStarted, K::kSelected,  K::kAttemptStarted, K::kSolved,
      K::kSolved,         K::kEstimated, K::kAssessed};
  ASSERT_EQ(KindsOf(result->events), kinds);
  // The solves are those of the choice of engine.select (an input of this
  // node), asked here for the same request.
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = c.eps;
  query.devices = c.devices;
  query.targets = c.targets;
  const Result<OdeSelection> selection = SelectOde(cards, query);
  ASSERT_TRUE(selection.ok());
  ASSERT_TRUE(selection->chosen.has_value());
  const OdeCandidate& chosen =
      selection->candidates.at(selection->chosen.value_or(0));
  const std::uint64_t n = chosen.coarse_steps;
  const std::vector<std::uint64_t> steps{0, 0, n, n, 2 * n, 0, 0};
  for (std::size_t i = 0; i < kinds.size(); ++i) {
    EXPECT_EQ(result->events[i].elapsed, static_cast<std::int64_t>(i) * kTick);
    EXPECT_EQ(result->events[i].steps, steps[i]);
  }
  EXPECT_EQ(clock.readings(), 7);
  EXPECT_EQ(result->retry, RetryDecision::kNotNeeded);
  EXPECT_EQ(Phase(*result, RunPhase::kSelection), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kEstimation), 2 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kSolve), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kControl), 1 * kTick);
  EXPECT_EQ(Phase(*result, RunPhase::kAssessment), 1 * kTick);
  EXPECT_EQ(result->charges.wall_time, 6 * kTick);
  EXPECT_EQ(PhaseSum(*result), result->charges.wall_time);
  // Two targets estimated from one pair of solves: each solve made once.
  ASSERT_EQ(result->attempts.size(), 1U);
  EXPECT_EQ(result->attempts[0].card, chosen.card);
  EXPECT_EQ(result->attempts[0].coarse_steps, n);
  const std::uint64_t solved[] = {n, 2 * n};
  ExpectCharged(*result, Solves(c, chosen.card, solved));
  EXPECT_EQ(result->charges.estimate_work.observations, 4U);
  EXPECT_EQ(result->charges.estimate_work.observed_values,
            2U * (1U + c.times.size()));
  EXPECT_EQ(result->charges.estimate_work.assessments, 2U);
  EXPECT_TRUE(result->charges.peak_memory.measured());
  EXPECT_GT(result->charges.peak_memory.bytes(), 0U);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
}

// What a budget gives on the WorkClock for the retrying request (forward
// Euler: N = 10, then N' = 20), derived here from run.h: the first solve
// starts while the elapsed time is below the budget; every later solve
// starts only if its predicted time (the measured time of the solves so
// far over their weighted work, times its weighted work, rounded up) fits
// the remaining time; the retry is scheduled only if both its solves fit.
struct Expected {
  std::vector<RunEventKind> kinds;
  std::vector<std::uint64_t> solves;  // the steps of each solve made
  Outcome outcome = Outcome::kFailed;
  Nanoseconds wall{0};
};

Expected Derive(Nanoseconds limit, const Case& c, double first_estimate,
                double retry_estimate) {
  const WorkWeights weights = FrozenWeights();
  const std::uint64_t solves[] = {10, 20, 20, 40};
  double weight[4] = {};
  for (std::size_t i = 0; i < 4; ++i) {
    weight[i] =
        Weighted(SolveHere("ode.forward_euler", c.eps, solves[i], c.times).work,
                 weights);
  }
  Expected e;
  Nanoseconds t{0};
  Nanoseconds done_time{0};
  double done_weight = 0.0;
  const auto solve = [&](std::size_t i) {
    t += static_cast<std::int64_t>(solves[i]) * kPerStep;
    done_time += static_cast<std::int64_t>(solves[i]) * kPerStep;
    done_weight += weight[i];
    e.kinds.push_back(K::kSolved);
    e.solves.push_back(solves[i]);
  };
  const auto fits = [&](Nanoseconds predicted) {
    return t < limit && predicted <= limit - t;
  };
  const auto stop = [&]() {
    e.kinds.push_back(K::kStopped);
    e.kinds.push_back(K::kAssessed);
    e.outcome = Outcome::kBudgetExceeded;
    e.wall = t;
    return e;
  };
  const auto end = [&](double estimate) {
    e.kinds.push_back(K::kAssessed);
    e.wall = t;
    if (t > limit) {
      e.outcome = Outcome::kBudgetExceeded;
    } else if (estimate <= c.targets[0].tolerance) {
      e.outcome = Outcome::kTargetMet;
    } else {
      e.outcome = Outcome::kTargetMissed;
    }
    return e;
  };
  e.kinds = {K::kRequestStarted, K::kSelected, K::kAttemptStarted};
  solve(0);
  if (!fits(Scaled(done_time, weight[1], done_weight))) {
    return stop();
  }
  solve(1);
  e.kinds.push_back(K::kEstimated);
  if (first_estimate <= c.targets[0].tolerance || t > limit) {
    return end(first_estimate);
  }
  const Nanoseconds retry = Scaled(done_time, weight[2], done_weight) +
                            Scaled(done_time, weight[3], done_weight);
  if (!fits(retry)) {
    return end(first_estimate);
  }
  e.kinds.push_back(K::kRetryScheduled);
  e.kinds.push_back(K::kAttemptStarted);
  solve(2);
  if (!fits(Scaled(done_time, weight[3], done_weight))) {
    return stop();
  }
  solve(3);
  e.kinds.push_back(K::kEstimated);
  return end(retry_estimate);
}

TEST(Charges, BindingClockStopsWithinBudget) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  // The estimates of both attempts, from solves made here (forward Euler,
  // order 1).
  const MethodCard& card =
      internal_engine_run_test::CardOf(cards, "ode.forward_euler");
  const auto estimate = [&](std::uint64_t n) {
    return internal_engine_run_test::EstimateHere(
        card, SelectQoi::kEndpoint, SolveHere(card.id, c.eps, n, c.times),
        SolveHere(card.id, c.eps, 2 * n, c.times));
  };
  const double first = estimate(10);
  const double retry = estimate(20);
  ASSERT_GT(first, c.targets[0].tolerance);
  // Budgets around each boundary: the first solve (10 steps), the second
  // (30), the retry (90).
  const std::int64_t budgets_ns[] = {5000,  9999,  10000, 10001, 29999, 30000,
                                     30001, 89999, 90000, 90001, 200000};
  int stopped = 0;
  int over_first_solve = 0;
  for (const std::int64_t ns : budgets_ns) {
    const Nanoseconds limit(ns);
    SCOPED_TRACE("budget " + std::to_string(ns) + " ns");
    const Expected expected = Derive(limit, c, first, retry);
    WorkClock clock(kPerStep);
    const Result<OdeRunResult> result = RunOde(
        cards, RequestOf(c, static_cast<double>(ns) / 1e9), clock.control());
    ASSERT_TRUE(result.ok()) << result.status().message();
    EXPECT_EQ(KindsOf(result->events), expected.kinds);
    EXPECT_EQ(result->verdict.outcome, expected.outcome);
    EXPECT_EQ(result->charges.wall_time, expected.wall);
    EXPECT_EQ(PhaseSum(*result), result->charges.wall_time);
    if (result->state == RunState::kStoppedByBudget) {
      ++stopped;
      EXPECT_EQ(result->verdict.outcome, Outcome::kBudgetExceeded);
    }
    // Within the budget whenever the first solve fits it: only the first
    // solve, which has no measured rate, can pass it.
    if (limit >= 10 * kPerStep) {
      EXPECT_LE(result->charges.wall_time, limit);
    } else {
      ++over_first_solve;
      EXPECT_EQ(result->charges.wall_time, 10 * kPerStep);
    }
    // The solves are those derived here, in the events and in the charges.
    std::vector<std::uint64_t> events;
    for (const RunEvent& event : result->events) {
      if (event.kind == K::kSolved) {
        events.push_back(event.steps);
      }
    }
    EXPECT_EQ(events, expected.solves);
    ExpectCharged(*result, Solves(c, "ode.forward_euler", expected.solves));
  }
  // Stopped: below 30 us (5 budgets); past the budget: 5 and 9.999 us.
  EXPECT_EQ(stopped, 5);
  EXPECT_EQ(over_first_solve, 2);
}

TEST(Charges, TickingBudgetJudgesTheWholeRequest) {
  // On the ticking clock every event costs a tick, so the overhead of the
  // events counts. The retrying request reaches `estimated` at 5 ticks after
  // two solves of one tick each; the retry's predicted time is 2 ticks over
  // the weighted work of the solves with 10 and 20 steps, times that of the
  // solves with 20 and 40 steps, each rounded up (computed here).
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  const WorkWeights weights = FrozenWeights();
  std::vector<double> no_times;
  const auto weight = [&](std::uint64_t n) {
    return Weighted(SolveHere("ode.forward_euler", c.eps, n, no_times).work,
                    weights);
  };
  const double done = weight(10) + weight(20);
  const Nanoseconds predicted =
      Scaled(2 * kTick, weight(20), done) + Scaled(2 * kTick, weight(40), done);
  // 2 ms x 20/30 and 2 ms x 40/30, each rounded up: 4 ms and 1 ns.
  ASSERT_EQ(predicted, 4 * kTick + Nanoseconds(1));
  struct Budget {
    double ticks;
    std::vector<RunEventKind> kinds;
    Outcome outcome;
    RetryDecision retry;
  };
  const Budget budgets[] = {
      // 5 + 4 > 5.5 (in ticks; the prediction is 4 ticks and 1 ns): no retry;
      // the assessment's reading at 6 ticks passes
      // the budget, so the verdict on the whole request is budget_exceeded.
      {5.5,
       {K::kRequestStarted, K::kSelected, K::kAttemptStarted, K::kSolved,
        K::kSolved, K::kEstimated, K::kAssessed},
       Outcome::kBudgetExceeded,
       RetryDecision::kOverBudget},
      // 5 + 4 <= 10: the retry is scheduled; at its attempt_started (7
      // ticks) 7 + 4 > 10, so its solves do not start and the request stops.
      {10.0,
       {K::kRequestStarted, K::kSelected, K::kAttemptStarted, K::kSolved,
        K::kSolved, K::kEstimated, K::kRetryScheduled, K::kAttemptStarted,
        K::kStopped, K::kAssessed},
       Outcome::kBudgetExceeded,
       RetryDecision::kScheduled},
      // 7 + 4 (and 1 ns) <= 13: the retry runs; its solve with 40 steps is
      // predicted
      // at solved (8 ticks) from three ticks over the weight of 10 + 20 + 20
      // steps, which fits only from 8 + that prediction on.
      {13.0,
       {K::kRequestStarted, K::kSelected, K::kAttemptStarted, K::kSolved,
        K::kSolved, K::kEstimated, K::kRetryScheduled, K::kAttemptStarted,
        K::kSolved, K::kSolved, K::kEstimated, K::kAssessed},
       Outcome::kTargetMet,
       RetryDecision::kScheduled},
  };
  // At the retry's attempt_started, 7 ticks plus 4 ticks and 1 ns fits 13
  // ticks; at its solved (8 ticks), so does the prediction of the solve with
  // 40 steps.
  ASSERT_LE(8 * kTick + Scaled(3 * kTick, weight(40), done + weight(20)),
            13 * kTick);
  for (const Budget& b : budgets) {
    SCOPED_TRACE("budget " + std::to_string(b.ticks) + " ticks");
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const double seconds = b.ticks * static_cast<double>(kTick.count()) / 1e9;
    const Result<OdeRunResult> result =
        RunOde(cards, RequestOf(c, seconds), control);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(KindsOf(result->events), b.kinds);
    EXPECT_EQ(result->verdict.outcome, b.outcome);
    EXPECT_EQ(result->retry, b.retry);
    EXPECT_EQ(result->retry_predicted_time, predicted);
    EXPECT_EQ(result->charges.wall_time,
              static_cast<std::int64_t>(b.kinds.size() - 1) * kTick);
  }
}

void ExpectSameEstimateWork(const EstimateWork& a, const EstimateWork& b) {
  EXPECT_EQ(a.observations, b.observations);
  EXPECT_EQ(a.observed_values, b.observed_values);
  EXPECT_EQ(a.assessments, b.assessments);
  EXPECT_EQ(a.unavailable, b.unavailable);
}

// A sink and a step observer that change every input of the caller they can
// reach, at every call.
struct Mutator {
  std::vector<SelectTarget>* targets = nullptr;
  std::vector<double>* times = nullptr;
  std::vector<MethodCard>* cards = nullptr;
  std::vector<std::string_view>* devices = nullptr;
  int calls = 0;

  void Mutate() {
    ++calls;
    for (SelectTarget& target : *targets) {
      target.tolerance *= 1000.0;
    }
    for (double& t : *times) {
      t = 0.5;
    }
    for (MethodCard& card : *cards) {
      card.order += 1;
      for (CardEstimator& estimator : card.estimators) {
        estimator.safety_factor *= 10.0;
      }
    }
    for (std::string_view& device : *devices) {
      device = "none";
    }
  }
  static void Notify(void* data, const RunEvent& event) noexcept {
    static_cast<void>(event);
    static_cast<Mutator*>(data)->Mutate();
  }
  static void Step(void* data, std::int64_t level, double time,
                   std::span<const double> state) noexcept {
    static_cast<void>(level);
    static_cast<void>(time);
    static_cast<void>(state);
    static_cast<Mutator*>(data)->Mutate();
  }
};

TEST(Charges, CallbacksChangeNoNumber) {
  std::vector<OdeRunResult> results;
  for (const bool mutate : {false, true}) {
    std::vector<MethodCard> cards = OdeCards();
    // A sampled_max target, so the observation times are used.
    Case c = RetryCase(cards, SelectQoi::kSampledMax);
    const OdeRunRequest request = RequestOf(c);
    Mutator mutator{&c.targets, &c.times, &cards, &c.devices};
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    if (mutate) {
      control.sink = {&Mutator::Notify, &mutator};
      control.step_observer = {&Mutator::Step, &mutator};
    }
    Result<OdeRunResult> result = RunOde(cards, request, control);
    ASSERT_TRUE(result.ok()) << result.status().message();
    if (mutate) {
      EXPECT_GT(mutator.calls, 12);
    }
    results.push_back(std::move(result).value());
  }
  const OdeRunResult& plain = results[0];
  const OdeRunResult& mutated = results[1];
  ASSERT_EQ(plain.events.size(), mutated.events.size());
  for (std::size_t i = 0; i < plain.events.size(); ++i) {
    EXPECT_TRUE(SameEvent(plain.events[i], mutated.events[i]));
  }
  ASSERT_EQ(plain.attempts.size(), mutated.attempts.size());
  ASSERT_EQ(plain.attempts.size(), 2U);
  for (std::size_t a = 0; a < plain.attempts.size(); ++a) {
    EXPECT_EQ(plain.attempts[a].coarse_steps, mutated.attempts[a].coarse_steps);
    EXPECT_EQ(plain.attempts[a].endpoint, mutated.attempts[a].endpoint);
    EXPECT_EQ(plain.attempts[a].samples, mutated.attempts[a].samples);
    EXPECT_FALSE(plain.attempts[a].samples.empty());
    ExpectSameWork(plain.attempts[a].coarse_work.value_or(OdeWorkCounts{}),
                   mutated.attempts[a].coarse_work.value_or(OdeWorkCounts{}));
    ExpectSameWork(plain.attempts[a].fine_work.value_or(OdeWorkCounts{}),
                   mutated.attempts[a].fine_work.value_or(OdeWorkCounts{}));
    ExpectSameTimeWork(plain.attempts[a].time_work,
                       mutated.attempts[a].time_work);
    ExpectSameObserveWork(plain.attempts[a].observe_work,
                          mutated.attempts[a].observe_work);
    ExpectSameEstimateWork(plain.attempts[a].estimate_work,
                           mutated.attempts[a].estimate_work);
    EXPECT_EQ(plain.attempts[a].time, mutated.attempts[a].time);
    EXPECT_EQ(plain.attempts[a].estimates.front().assessment.estimate(),
              mutated.attempts[a].estimates.front().assessment.estimate());
  }
  EXPECT_EQ(plain.verdict.outcome, mutated.verdict.outcome);
  EXPECT_EQ(plain.retry_predicted_time, mutated.retry_predicted_time);
  EXPECT_EQ(plain.charges.phase_time, mutated.charges.phase_time);
  ExpectSameWork(plain.charges.solve_work, mutated.charges.solve_work);
  ExpectSameObserveWork(plain.charges.observe_work,
                        mutated.charges.observe_work);
  ExpectSameTimeWork(plain.charges.time_work, mutated.charges.time_work);
  ExpectSameEstimateWork(plain.charges.estimate_work,
                         mutated.charges.estimate_work);
  EXPECT_EQ(plain.charges.wall_time, mutated.charges.wall_time);
  EXPECT_GT(plain.charges.observe_work.samples, 0U);
  EXPECT_EQ(plain.charges.weighted_work, mutated.charges.weighted_work);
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
  };
  const Bad bad[] = {
      {"zero time", 0.0, 1, false},
      {"negative time", -1.0, 1, false},
      {"NaN time", std::nan(""), 1, false},
      {"infinite time", std::numeric_limits<double>::infinity(), 1, false},
      {"zero memory", 1.0, 0, false},
      {"sampled_max without times", 1.0, 1, true},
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
