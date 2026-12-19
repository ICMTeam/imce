// SPDX-License-Identifier: Apache-2.0
// At most one retry within the remaining budget, and cancellation at safe
// points (acceptance A2).
//
// Retry.AtMostOneOnEveryCandidate runs, at the four scales of benchmark A and
// for an endpoint and a sampled_max target, one request per candidate of the
// selection that is stable, applicable and has a prediction: its tolerance
// is the candidate's predicted estimate times (1 + 1e-9), so the selection
// chooses near that candidate. For each run the test computes here, from
// solves made with Solve() of solvers.ode and the formula
// s max|O_N - O_2N| / (2^p - 1), the estimate of each attempt, and decides
// from these: whether the first attempt missed its target, the retry's N'
// (the smallest ladder value above N with estimate (N/N')^p within the
// tolerance, the ladder read from ode_rule.json), the retry's predicted time
// (the measured time of the first attempt's solves over their weighted work,
// times the weighted work of each retry solve, rounded up, the work weighted
// here with the weights of ode_rule.json) and the final verdict; it compares
// them with the record. Retry.OverBudget checks the boundary of the
// remaining budget on a clock proportional to the work.
// Retry.CancelAtEveryEvent cancels at every event of a retrying run, whose
// events are written here, and checks that the run stops at the next safe
// point with failed/cancelled and a complete record.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "run_test_util.h"

namespace imce {
namespace {

using internal_engine_run_test::CardOf;
using internal_engine_run_test::Case;
using internal_engine_run_test::Direct;
using internal_engine_run_test::EstimateHere;
using internal_engine_run_test::ExpectSameWork;
using internal_engine_run_test::FrozenWeights;
using internal_engine_run_test::Integer;
using internal_engine_run_test::KindsOf;
using internal_engine_run_test::kPerStep;
using internal_engine_run_test::kTick;
using internal_engine_run_test::Member;
using internal_engine_run_test::ObservationSet;
using internal_engine_run_test::OdeCards;
using internal_engine_run_test::ReadJson;
using internal_engine_run_test::Recorder;
using internal_engine_run_test::RequestOf;
using internal_engine_run_test::RetryCase;
using internal_engine_run_test::SameEvent;
using internal_engine_run_test::Scaled;
using internal_engine_run_test::SolveHere;
using internal_engine_run_test::Sum;
using internal_engine_run_test::TickingClock;
using internal_engine_run_test::Weighted;
using internal_engine_run_test::WorkClock;

using K = RunEventKind;

// The relative difference allowed between the estimate of the record and
// the one computed here: kernels.estimate rounds s d / (2^p - 1) once, the
// formula here up to three times (CODING_STANDARD 3.11), so they agree to a
// few units in the last place.
constexpr double kEstimateAgreement = 1e-12;

// The ladder of ode_rule.json: N = base 2^k, k = 0..k_max.
std::vector<std::uint64_t> Ladder() {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& ladder = Member(rule, "ladder");
  const auto base = static_cast<std::uint64_t>(Integer(Member(ladder, "base")));
  const auto k_max = Integer(Member(ladder, "k_max"));
  std::vector<std::uint64_t> steps;
  for (std::int64_t k = 0; k <= k_max; ++k) {
    steps.push_back(base << static_cast<std::uint64_t>(k));
  }
  return steps;
}

// N': the smallest ladder value above N whose scaled estimate is within the
// tolerance; 0 if none.
std::uint64_t RetryStepsHere(const std::vector<std::uint64_t>& ladder,
                             std::uint64_t n, std::uint64_t order,
                             double estimate, double tolerance) {
  for (const std::uint64_t next : ladder) {
    const double scaled =
        estimate * std::pow(static_cast<double>(n) / static_cast<double>(next),
                            static_cast<double>(order));
    if (next > n && scaled <= tolerance) {
      return next;
    }
  }
  return 0;
}

// The two solves of an attempt, made here.
struct Pair {
  Direct coarse;
  Direct fine;
};

Pair SolvePair(const std::string& card, double eps, std::uint64_t n,
               const std::vector<double>& times) {
  return {SolveHere(card, eps, n, times), SolveHere(card, eps, 2 * n, times)};
}

// The estimate of one target computed here, and the record's agrees.
double ExpectEstimate(const OdeAttempt& attempt, const MethodCard& card,
                      SelectQoi qoi, const Pair& pair) {
  const double here = EstimateHere(card, qoi, pair.coarse, pair.fine);
  EXPECT_EQ(attempt.estimates.size(), 1U);
  if (attempt.estimates.size() == 1) {
    EXPECT_TRUE(attempt.estimates[0].assessment.available());
    EXPECT_NEAR(
        attempt.estimates[0].assessment.estimate().value_or(std::nan("")), here,
        kEstimateAgreement * here);
  }
  return here;
}

TEST(Retry, AtMostOneOnEveryCandidate) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::vector<std::uint64_t> ladder = Ladder();
  const WorkWeights weights = FrozenWeights();
  const std::string_view devices[] = {"cpu"};
  int runs = 0;
  int retried = 0;
  int met_after_retry = 0;
  for (const char* eps_text : {"1", "0.1", "0.01", "0.001"}) {
    const double eps = std::stod(eps_text);
    const std::vector<double> times = ObservationSet(eps_text);
    for (const SelectQoi qoi : {SelectQoi::kEndpoint, SelectQoi::kSampledMax}) {
      const SelectTarget probe[] = {{qoi, 1.0}};
      OdeSelectQuery query;
      query.model = "relaxation";
      query.epsilon = eps;
      query.devices = devices;
      query.targets = probe;
      const Result<OdeSelection> selection = SelectOde(cards, query);
      ASSERT_TRUE(selection.ok());
      for (const OdeCandidate& candidate : selection->candidates) {
        if (candidate.predicted_estimates.empty() ||
            candidate.exclusion == SelectExclusion::kUnstable ||
            candidate.exclusion == SelectExclusion::kNotApplicable) {
          continue;
        }
        Case c;
        c.eps = eps;
        c.times = times;
        c.targets = {
            {qoi, candidate.predicted_estimates.front() * (1.0 + 1e-9)}};
        const double tolerance = c.targets.front().tolerance;
        SCOPED_TRACE(std::string(eps_text) + " " +
                     std::string(SelectQoiName(qoi)) + " " + candidate.card +
                     " N " + std::to_string(candidate.coarse_steps));
        TickingClock clock(kTick);
        RunControl control;
        control.clock = &clock;
        const Result<OdeRunResult> result =
            RunOde(cards, RequestOf(c), control);
        ASSERT_TRUE(result.ok()) << result.status().message();
        ++runs;
        ASSERT_EQ(result->state, RunState::kCompleted);
        ASSERT_GE(result->attempts.size(), 1U);
        ASSERT_LE(result->attempts.size(), 2U);
        int retry_events = 0;
        for (const RunEvent& event : result->events) {
          retry_events += event.kind == K::kRetryScheduled ? 1 : 0;
        }
        EXPECT_LE(retry_events, 1);

        // The first attempt, recomputed here; the decisions below use the
        // estimate computed here.
        const OdeAttempt& first = result->attempts.front();
        const MethodCard& card = CardOf(cards, first.card);
        const Pair pair = SolvePair(first.card, eps, first.coarse_steps, times);
        ASSERT_TRUE(pair.coarse.ok && pair.fine.ok);
        ExpectSameWork(first.coarse_work.value_or(OdeWorkCounts{}),
                       pair.coarse.work);
        ExpectSameWork(first.fine_work.value_or(OdeWorkCounts{}),
                       pair.fine.work);
        const double first_estimate = ExpectEstimate(first, card, qoi, pair);
        if (first_estimate <= tolerance) {
          EXPECT_EQ(result->retry, RetryDecision::kNotNeeded);
          EXPECT_EQ(result->attempts.size(), 1U);
          EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
          EXPECT_EQ(retry_events, 0);
          continue;
        }
        const std::uint64_t n1 = RetryStepsHere(
            ladder, first.coarse_steps, card.order, first_estimate, tolerance);
        ASSERT_NE(n1, 0U) << "no N' on the ladder";
        ASSERT_EQ(result->retry, RetryDecision::kScheduled);
        ASSERT_EQ(result->attempts.size(), 2U);
        ++retried;
        std::printf("retried: %s %s %s N=%llu N'=%llu\n", eps_text,
                    std::string(SelectQoiName(qoi)).c_str(), first.card.c_str(),
                    static_cast<unsigned long long>(first.coarse_steps),
                    static_cast<unsigned long long>(n1));
        ASSERT_TRUE(result->first_verdict.has_value());
        EXPECT_EQ(result->first_verdict.value_or(Verdict{}).outcome,
                  Outcome::kTargetMissed);
        const OdeAttempt& second = result->attempts.back();
        EXPECT_EQ(second.card, first.card);
        EXPECT_EQ(second.coarse_steps, n1);
        // The predicted time: the first attempt's two solves took two ticks
        // (attempt_started to solved, solved to solved).
        const Pair retry_pair = SolvePair(second.card, eps, n1, times);
        ASSERT_TRUE(retry_pair.coarse.ok && retry_pair.fine.ok);
        const double done = Weighted(pair.coarse.work, weights) +
                            Weighted(pair.fine.work, weights);
        const Nanoseconds predicted =
            Scaled(2 * kTick, Weighted(retry_pair.coarse.work, weights), done) +
            Scaled(2 * kTick, Weighted(retry_pair.fine.work, weights), done);
        EXPECT_EQ(result->retry_predicted_time, predicted);
        // The retry, recomputed here: its solves and estimate, and the
        // verdict on its evidence.
        ExpectSameWork(second.coarse_work.value_or(OdeWorkCounts{}),
                       retry_pair.coarse.work);
        ExpectSameWork(second.fine_work.value_or(OdeWorkCounts{}),
                       retry_pair.fine.work);
        const double final_estimate =
            ExpectEstimate(second, card, qoi, retry_pair);
        const Outcome expected = final_estimate <= tolerance
                                     ? Outcome::kTargetMet
                                     : Outcome::kTargetMissed;
        EXPECT_EQ(result->verdict.outcome, expected);
        met_after_retry += expected == Outcome::kTargetMet ? 1 : 0;
        const std::uint64_t n0 = first.coarse_steps;
        const std::vector<std::uint64_t> steps{0,  0,  n0, n0,     2 * n0, 0,
                                               n1, n1, n1, 2 * n1, 0,      0};
        EXPECT_EQ(KindsOf(result->events),
                  (std::vector<RunEventKind>{
                      K::kRequestStarted, K::kSelected, K::kAttemptStarted,
                      K::kSolved, K::kSolved, K::kEstimated, K::kRetryScheduled,
                      K::kAttemptStarted, K::kSolved, K::kSolved, K::kEstimated,
                      K::kAssessed}));
        for (std::size_t i = 0; i < steps.size() && i < result->events.size();
             ++i) {
          EXPECT_EQ(result->events[i].steps, steps[i]) << i;
        }
      }
    }
  }
  std::printf("runs %d, retried %d, target met after the retry %d\n", runs,
              retried, met_after_retry);
  // 42 candidates with a prediction at eps = 1 and 0.1, 36 at 0.01 and 30 at
  // 0.001, for each of the two targets.
  EXPECT_EQ(runs, 2 * (42 + 42 + 36 + 30));
  EXPECT_EQ(retried, 10);
  EXPECT_EQ(met_after_retry, retried);
}

TEST(Retry, OverBudget) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  const WorkWeights weights = FrozenWeights();
  // The request chooses forward Euler with N = 10 and retries with N' = 20
  // (asserted below). On a clock of one microsecond per step the first
  // attempt's solves take 10 + 20 steps; the retry's predicted time is their
  // time over their weighted work times the weighted work of the solves
  // with 20 and 40 steps, each rounded up.
  const Direct c10 = SolveHere("ode.forward_euler", c.eps, 10, c.times);
  const Direct c20 = SolveHere("ode.forward_euler", c.eps, 20, c.times);
  const Direct c40 = SolveHere("ode.forward_euler", c.eps, 40, c.times);
  const Nanoseconds decision = 30 * kPerStep;
  const double done = Weighted(c10.work, weights) + Weighted(c20.work, weights);
  const Nanoseconds predicted =
      Scaled(decision, Weighted(c20.work, weights), done) +
      Scaled(decision, Weighted(c40.work, weights), done);
  EXPECT_EQ(predicted, 60 * kPerStep);
  // The budget is compared in seconds, as Assess() compares the wall time:
  // the time of a completed retry in seconds fits; the next smaller double,
  // half a nanosecond less and one nanosecond less do not.
  const double boundary =
      static_cast<double>((decision + predicted).count()) / 1e9;
  struct Budget {
    const char* what;
    double seconds;
    bool fits;
  };
  const Budget budgets[] = {
      {"exactly the retry's end", boundary, true},
      {"the next smaller double", std::nextafter(boundary, 0.0), false},
      {"0.5 ns less",
       (static_cast<double>((decision + predicted).count()) - 0.5) / 1e9,
       false},
      {"1 ns less",
       static_cast<double>((decision + predicted - Nanoseconds(1)).count()) /
           1e9,
       false},
  };
  for (const Budget& budget : budgets) {
    SCOPED_TRACE(budget.what);
    const bool fits = budget.fits;
    WorkClock clock(kPerStep);
    const Result<OdeRunResult> result =
        RunOde(cards, RequestOf(c, budget.seconds), clock.control());
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->retry_predicted_time, predicted);
    ASSERT_FALSE(result->attempts.empty());
    EXPECT_EQ(result->attempts[0].card, "ode.forward_euler");
    EXPECT_EQ(result->attempts[0].coarse_steps, 10U);
    if (fits) {
      EXPECT_EQ(result->retry, RetryDecision::kScheduled);
      ASSERT_EQ(result->attempts.size(), 2U);
      EXPECT_EQ(result->attempts[1].coarse_steps, 20U);
      EXPECT_EQ(result->charges.wall_time, 90 * kPerStep);
      EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
    } else {
      EXPECT_EQ(result->retry, RetryDecision::kOverBudget);
      EXPECT_EQ(result->attempts.size(), 1U);
      EXPECT_EQ(result->charges.wall_time, 30 * kPerStep);
      EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
      EXPECT_EQ(KindsOf(result->events),
                (std::vector<RunEventKind>{
                    K::kRequestStarted, K::kSelected, K::kAttemptStarted,
                    K::kSolved, K::kSolved, K::kEstimated, K::kAssessed}));
    }
    EXPECT_LE(static_cast<double>(result->charges.wall_time.count()) / 1e9,
              budget.seconds);
  }
}

TEST(Retry, ExceededMemoryAllowsNoRetry) {
  // A memory budget of one byte is exceeded by any measured peak: the first
  // attempt is assessed budget_exceeded, so no retry is scheduled.
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  OdeRunRequest request = RequestOf(c);
  request.budget.memory_bytes = 1;
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> result = RunOde(cards, request, control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result->retry, RetryDecision::kNotNeeded);
  EXPECT_EQ(result->attempts.size(), 1U);
  EXPECT_FALSE(result->first_verdict.has_value());
  EXPECT_EQ(result->verdict.outcome, Outcome::kBudgetExceeded);
  EXPECT_GT(result->charges.peak_memory.bytes(), 1U);
  EXPECT_EQ(KindsOf(result->events),
            (std::vector<RunEventKind>{
                K::kRequestStarted, K::kSelected, K::kAttemptStarted,
                K::kSolved, K::kSolved, K::kEstimated, K::kAssessed}));
}

TEST(Retry, CancelAtEveryEvent) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  // The events of the retrying run (forward Euler, N = 10, N' = 20), and
  // whether each is a safe point (run.h): request_started, selected,
  // attempt_started, solved with N steps and retry_scheduled.
  struct Expected {
    std::uint64_t steps;
    std::uint32_t attempt;
    RunEventKind kind;
    bool safe;
  };
  const Expected full[] = {
      {0, 0, K::kRequestStarted, true},  {0, 0, K::kSelected, true},
      {10, 0, K::kAttemptStarted, true}, {10, 0, K::kSolved, true},
      {20, 0, K::kSolved, false},        {0, 0, K::kEstimated, false},
      {20, 1, K::kRetryScheduled, true}, {20, 1, K::kAttemptStarted, true},
      {20, 1, K::kSolved, true},         {40, 1, K::kSolved, false},
      {0, 1, K::kEstimated, false},      {0, 1, K::kAssessed, false},
  };
  constexpr std::size_t kEvents = std::size(full);
  int cancelled = 0;
  for (std::uint64_t k = 0; k < kEvents; ++k) {
    SCOPED_TRACE("cancel at event " + std::to_string(k));
    std::size_t stop = kEvents;
    for (std::size_t i = k; i < kEvents; ++i) {
      if (full[i].safe) {
        stop = i;
        break;
      }
    }
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    recorder.cancel_at = k;
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    control.cancellation = &cancellation;
    control.sink = recorder.sink();
    const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
    ASSERT_TRUE(result.ok()) << result.status().message();
    const OdeRunResult& record = *result;
    ASSERT_EQ(recorder.events.size(), record.events.size());
    for (std::size_t i = 0; i < record.events.size(); ++i) {
      EXPECT_TRUE(SameEvent(recorder.events[i], record.events[i]));
    }
    const std::size_t shown = stop == kEvents ? kEvents : stop + 1;
    ASSERT_GE(record.events.size(), shown);
    for (std::size_t i = 0; i < shown; ++i) {
      EXPECT_EQ(record.events[i].kind, full[i].kind) << i;
      EXPECT_EQ(record.events[i].attempt, full[i].attempt) << i;
      EXPECT_EQ(record.events[i].steps, full[i].steps) << i;
    }
    if (stop == kEvents) {
      // No safe point is left: the run ends as without cancellation.
      EXPECT_EQ(record.state, RunState::kCompleted);
      EXPECT_EQ(record.events.size(), kEvents);
      EXPECT_EQ(record.verdict.outcome, Outcome::kTargetMet);
      continue;
    }
    ++cancelled;
    ASSERT_EQ(record.events.size(), stop + 3);
    EXPECT_EQ(record.events[stop + 1].kind, K::kStopped);
    EXPECT_EQ(record.events[stop + 1].state, RunState::kCancelled);
    EXPECT_EQ(record.events[stop + 2].kind, K::kAssessed);
    EXPECT_EQ(record.state, RunState::kCancelled);
    EXPECT_EQ(record.verdict.outcome, Outcome::kFailed);
    EXPECT_EQ(record.verdict.reason, FailureReason::kCancelled);
    EXPECT_EQ(record.events.back().outcome, Outcome::kFailed);
    EXPECT_EQ(record.events.back().reason, FailureReason::kCancelled);
    ASSERT_EQ(record.qoi_verdicts.size(), 1U);
    EXPECT_EQ(record.qoi_verdicts[0].finding, QoiFinding::kNotAssessed);
    // The record: the selection once `selected` was reached, the attempts
    // started, and the work of every solve made.
    EXPECT_EQ(record.selection.has_value(), stop >= 1);
    std::size_t attempts = 0;
    OdeWorkCounts solved;
    for (std::size_t i = 0; i <= stop; ++i) {
      attempts += full[i].kind == K::kAttemptStarted ? 1 : 0;
      if (full[i].kind == K::kSolved) {
        solved = Sum(
            solved,
            SolveHere("ode.forward_euler", c.eps, full[i].steps, c.times).work);
      }
    }
    EXPECT_EQ(record.attempts.size(), attempts);
    ExpectSameWork(record.charges.solve_work, solved);
    // A retry stopped at its retry_scheduled was scheduled, not run.
    EXPECT_EQ(record.retry, stop >= 6 ? RetryDecision::kScheduled
                                      : RetryDecision::kNotNeeded);
    Nanoseconds phases{0};
    for (const Nanoseconds time : record.charges.phase_time) {
      phases += time;
    }
    EXPECT_EQ(phases, record.charges.wall_time);
    EXPECT_EQ(record.charges.wall_time,
              static_cast<std::int64_t>(stop + 2) * kTick);
  }
  // Seen at once at events 0 to 3 and 6 to 8, at 4 and 5 at retry_scheduled
  // (6), at 9 to 11 never: 9 cancelled runs.
  EXPECT_EQ(cancelled, 9);
}

TEST(Retry, CancelledBeforeTheStart) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  RunCancellation cancellation;
  cancellation.Request();
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  control.cancellation = &cancellation;
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(KindsOf(result->events),
            (std::vector<RunEventKind>{K::kRequestStarted, K::kStopped,
                                       K::kAssessed}));
  EXPECT_FALSE(result->selection.has_value());
  EXPECT_TRUE(result->attempts.empty());
  EXPECT_EQ(result->verdict.outcome, Outcome::kFailed);
  EXPECT_EQ(result->verdict.reason, FailureReason::kCancelled);
}

TEST(Retry, CancelledAtSelectedBeforeInfeasible) {
  // A request no candidate can meet: a cancellation seen at `selected` wins
  // over the infeasible choice.
  const std::vector<MethodCard> cards = OdeCards();
  Case c;
  c.times = ObservationSet("1");
  c.targets = {{SelectQoi::kEndpoint, 1e-300}};
  RunCancellation cancellation;
  Recorder recorder;
  recorder.cancellation = &cancellation;
  recorder.cancel_at = 1;
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  control.cancellation = &cancellation;
  control.sink = recorder.sink();
  const Result<OdeRunResult> result = RunOde(cards, RequestOf(c), control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(KindsOf(result->events),
            (std::vector<RunEventKind>{K::kRequestStarted, K::kSelected,
                                       K::kStopped, K::kAssessed}));
  ASSERT_TRUE(result->selection.has_value());
  EXPECT_FALSE(result->selection.value_or(OdeSelection{}).chosen.has_value());
  EXPECT_EQ(result->verdict.outcome, Outcome::kFailed);
  EXPECT_EQ(result->verdict.reason, FailureReason::kCancelled);
}

}  // namespace
}  // namespace imce
