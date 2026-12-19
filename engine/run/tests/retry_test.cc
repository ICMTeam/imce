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
// s max|O_N - O_2N| / (2^p - 1), the estimate of each attempt, whether the
// first attempt missed its target, the retry's N' (the smallest ladder value
// above N with estimate (N/N')^p within the tolerance, the ladder read from
// ode_rule.json), the retry's predicted time (the first attempt's measured
// time times the ratio of the weighted work of the two candidates, weighted
// here from the frozen weights) and the final verdict, and compares them
// with the record. Retry.OverBudget checks the boundary of the remaining
// budget. Retry.CancelAtEverySafePoint cancels at every event of a retrying
// run and checks that the run stops at the next safe point with
// failed/cancelled and a complete record.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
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
using internal_engine_run_test::kTick;
using internal_engine_run_test::Member;
using internal_engine_run_test::ObservationSet;
using internal_engine_run_test::OdeCards;
using internal_engine_run_test::ReadJson;
using internal_engine_run_test::Recorder;
using internal_engine_run_test::RequestOf;
using internal_engine_run_test::RetryCase;
using internal_engine_run_test::SameEvent;
using internal_engine_run_test::SolveHere;
using internal_engine_run_test::Sum;
using internal_engine_run_test::TickingClock;
using internal_engine_run_test::Weighted;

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

// The two solves of an attempt, made here.
struct Pair {
  Direct coarse;
  Direct fine;
};

Pair SolvePair(const std::string& card, double eps, std::uint64_t n,
               const std::vector<double>& times) {
  return {SolveHere(card, eps, n, times), SolveHere(card, eps, 2 * n, times)};
}

// The estimates of the record agree with those computed here (the kernel
// rounds once, the formula here up to twice).
void ExpectEstimates(const OdeAttempt& attempt, const MethodCard& card,
                     std::span<const SelectTarget> targets, const Pair& pair,
                     std::vector<double>& here) {
  ASSERT_EQ(attempt.estimates.size(), targets.size());
  here.clear();
  for (std::size_t t = 0; t < targets.size(); ++t) {
    const double expected =
        EstimateHere(card, targets[t].qoi, pair.coarse, pair.fine);
    here.push_back(expected);
    ASSERT_TRUE(attempt.estimates[t].assessment.available());
    const double got =
        attempt.estimates[t].assessment.estimate().value_or(std::nan(""));
    EXPECT_NEAR(got, expected, 1e-12 * expected);
  }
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
        const OdeRunRequest request = RequestOf(c);
        TickingClock clock(kTick);
        RunControl control;
        control.clock = &clock;
        const Result<OdeRunResult> result = RunOde(cards, request, control);
        ASSERT_TRUE(result.ok()) << result.status().message();
        ++runs;
        ASSERT_EQ(result->state, RunState::kCompleted);
        ASSERT_GE(result->attempts.size(), 1U);
        ASSERT_LE(result->attempts.size(), 2U);
        int retry_events = 0;
        for (const RunEvent& event : result->events) {
          retry_events += event.kind == RunEventKind::kRetryScheduled ? 1 : 0;
        }
        EXPECT_LE(retry_events, 1);

        // The first attempt, recomputed here.
        const OdeAttempt& first = result->attempts.front();
        const MethodCard& card = CardOf(cards, first.card);
        const Pair pair = SolvePair(first.card, eps, first.coarse_steps, times);
        ASSERT_TRUE(pair.coarse.ok && pair.fine.ok);
        ExpectSameWork(*first.coarse_work, pair.coarse.work);
        ExpectSameWork(*first.fine_work, pair.fine.work);
        std::vector<double> estimates;
        ExpectEstimates(first, card, c.targets, pair, estimates);
        // The decision is made on the recorded estimate (equal to the one
        // here, above); a miss is an estimate above the tolerance.
        const double first_estimate =
            *first.estimates.front().assessment.estimate();
        const bool missed = first_estimate > tolerance;

        if (!missed) {
          EXPECT_EQ(result->retry, RetryDecision::kNotNeeded);
          EXPECT_EQ(result->attempts.size(), 1U);
          EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
          EXPECT_EQ(retry_events, 0);
          continue;
        }
        // N': the smallest ladder value above N whose scaled estimate is
        // within the tolerance.
        std::uint64_t expected_steps = 0;
        for (const std::uint64_t n : ladder) {
          const double scaled =
              first_estimate *
              std::pow(static_cast<double>(first.coarse_steps) /
                           static_cast<double>(n),
                       static_cast<double>(card.order));
          if (n > first.coarse_steps && scaled <= tolerance) {
            expected_steps = n;
            break;
          }
        }
        ASSERT_NE(expected_steps, 0U) << "no N' on the ladder";
        ASSERT_EQ(result->retry, RetryDecision::kRetried);
        ASSERT_EQ(result->attempts.size(), 2U);
        ++retried;
        std::printf("retried: %s %s %s N=%llu\n", eps_text,
                    std::string(SelectQoiName(qoi)).c_str(), first.card.c_str(),
                    static_cast<unsigned long long>(first.coarse_steps));
        ASSERT_TRUE(result->first_verdict.has_value());
        EXPECT_EQ(result->first_verdict->outcome, Outcome::kTargetMissed);
        const OdeAttempt& second = result->attempts.back();
        EXPECT_EQ(second.card, first.card);
        EXPECT_EQ(second.coarse_steps, expected_steps);
        // The predicted time: the first attempt's time (attempt_started to
        // estimated: three ticks) times the work ratio, weighted here.
        const Pair retry_pair =
            SolvePair(second.card, eps, second.coarse_steps, times);
        ASSERT_TRUE(retry_pair.coarse.ok && retry_pair.fine.ok);
        const double first_work =
            Weighted(Sum(pair.coarse.work, pair.fine.work), weights);
        const double retry_work = Weighted(
            Sum(retry_pair.coarse.work, retry_pair.fine.work), weights);
        EXPECT_EQ(first.time, 3 * kTick);
        const double predicted =
            std::ceil(static_cast<double>((3 * kTick).count()) *
                      (retry_work / first_work));
        ASSERT_TRUE(result->retry_predicted_time.has_value());
        EXPECT_EQ(static_cast<double>(result->retry_predicted_time->count()),
                  predicted);
        // The retry, recomputed here: its solves and estimate, and the
        // verdict on its evidence.
        ExpectSameWork(*second.coarse_work, retry_pair.coarse.work);
        ExpectSameWork(*second.fine_work, retry_pair.fine.work);
        std::vector<double> retry_estimates;
        ExpectEstimates(second, card, c.targets, retry_pair, retry_estimates);
        const double final_estimate =
            *second.estimates.front().assessment.estimate();
        const Outcome expected = final_estimate <= tolerance
                                     ? Outcome::kTargetMet
                                     : Outcome::kTargetMissed;
        EXPECT_EQ(result->verdict.outcome, expected);
        met_after_retry += expected == Outcome::kTargetMet ? 1 : 0;
        EXPECT_EQ(
            KindsOf(result->events),
            (std::vector<RunEventKind>{
                RunEventKind::kRequestStarted, RunEventKind::kSelected,
                RunEventKind::kAttemptStarted, RunEventKind::kSolved,
                RunEventKind::kSolved, RunEventKind::kEstimated,
                RunEventKind::kRetryScheduled, RunEventKind::kAttemptStarted,
                RunEventKind::kSolved, RunEventKind::kSolved,
                RunEventKind::kEstimated, RunEventKind::kAssessed}));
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
  // The predicted time of the retry, from a run with an ample budget.
  Nanoseconds predicted{0};
  {
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> ample = RunOde(cards, RequestOf(c), control);
    ASSERT_TRUE(ample.ok());
    ASSERT_EQ(ample->retry, RetryDecision::kRetried);
    predicted = ample->retry_predicted_time.value_or(Nanoseconds(-1));
  }
  // The decision is taken at `estimated` (5 ticks): the retry starts only if
  // 5 ticks + predicted fits the budget.
  for (const bool fits : {false, true}) {
    SCOPED_TRACE(fits ? "fits" : "does not fit");
    const Nanoseconds limit =
        5 * kTick + predicted - (fits ? Nanoseconds(0) : Nanoseconds(1));
    const double seconds = static_cast<double>(limit.count()) / 1e9;
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> result =
        RunOde(cards, RequestOf(c, seconds), control);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->retry_predicted_time, predicted);
    if (fits) {
      EXPECT_EQ(result->retry, RetryDecision::kRetried);
      EXPECT_EQ(result->attempts.size(), 2U);
      // 11 ticks of wall time; the verdict judges the 10 measured when the
      // assessment starts.
      const bool exceeded = 10 * kTick > limit;
      EXPECT_EQ(result->verdict.outcome,
                exceeded ? Outcome::kBudgetExceeded : Outcome::kTargetMet);
    } else {
      EXPECT_EQ(result->retry, RetryDecision::kOverBudget);
      EXPECT_EQ(result->attempts.size(), 1U);
      EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
      EXPECT_EQ(KindsOf(result->events),
                (std::vector<RunEventKind>{
                    RunEventKind::kRequestStarted, RunEventKind::kSelected,
                    RunEventKind::kAttemptStarted, RunEventKind::kSolved,
                    RunEventKind::kSolved, RunEventKind::kEstimated,
                    RunEventKind::kAssessed}));
    }
  }
}

// Whether an event of a run is a safe point (see run.h).
bool SafePoint(const RunEvent& event, std::uint64_t coarse_steps) {
  switch (event.kind) {
    case RunEventKind::kRequestStarted:
    case RunEventKind::kSelected:
    case RunEventKind::kAttemptStarted:
    case RunEventKind::kRetryScheduled:
      return true;
    case RunEventKind::kSolved:
      return event.steps == coarse_steps;
    default:
      return false;
  }
}

TEST(Retry, CancelAtEverySafePoint) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  const OdeRunRequest request = RequestOf(c);
  std::vector<RunEvent> full;
  std::vector<std::uint64_t> coarse;  // the coarse N of each attempt
  {
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> result = RunOde(cards, request, control);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->retry, RetryDecision::kRetried);
    full = result->events;
    for (const OdeAttempt& attempt : result->attempts) {
      coarse.push_back(attempt.coarse_steps);
    }
  }
  ASSERT_EQ(full.size(), 12U);
  int cancelled = 0;
  for (std::uint64_t k = 0; k < full.size(); ++k) {
    SCOPED_TRACE("cancel at event " + std::to_string(k));
    // The run stops at the first safe point at or after event k.
    std::size_t stop = full.size();
    for (std::size_t i = k; i < full.size(); ++i) {
      if (SafePoint(full[i], coarse.at(full[i].attempt))) {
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
    const Result<OdeRunResult> result = RunOde(cards, request, control);
    ASSERT_TRUE(result.ok()) << result.status().message();
    const OdeRunResult& record = *result;
    // The sink saw exactly the recorded events.
    ASSERT_EQ(recorder.events.size(), record.events.size());
    for (std::size_t i = 0; i < record.events.size(); ++i) {
      EXPECT_TRUE(SameEvent(recorder.events[i], record.events[i]));
    }
    if (stop == full.size()) {
      // No safe point is left: the run ends as without cancellation.
      EXPECT_EQ(record.state, RunState::kCompleted);
      EXPECT_EQ(record.events.size(), full.size());
      continue;
    }
    ++cancelled;
    ASSERT_EQ(record.events.size(), stop + 3);
    for (std::size_t i = 0; i <= stop; ++i) {
      EXPECT_EQ(record.events[i].kind, full[i].kind);
      EXPECT_EQ(record.events[i].steps, full[i].steps);
    }
    EXPECT_EQ(record.events[stop + 1].kind, RunEventKind::kStopped);
    EXPECT_EQ(record.events[stop + 1].state, RunState::kCancelled);
    EXPECT_EQ(record.events[stop + 2].kind, RunEventKind::kAssessed);
    EXPECT_EQ(record.state, RunState::kCancelled);
    EXPECT_EQ(record.verdict.outcome, Outcome::kFailed);
    EXPECT_EQ(record.verdict.reason, FailureReason::kCancelled);
    EXPECT_EQ(record.events.back().outcome, Outcome::kFailed);
    EXPECT_EQ(record.events.back().reason, FailureReason::kCancelled);
    ASSERT_EQ(record.qoi_verdicts.size(), 1U);
    EXPECT_EQ(record.qoi_verdicts[0].finding, QoiFinding::kNotAssessed);
    // The record: the selection once `selected` was reached, the attempts
    // started, and every solve made charged.
    EXPECT_EQ(record.selection.has_value(), stop >= 1);
    OdeWorkCounts solved;
    std::size_t attempts = 0;
    for (std::size_t i = 0; i <= stop; ++i) {
      const RunEvent& event = record.events[i];
      if (event.kind == RunEventKind::kAttemptStarted) {
        ++attempts;
      }
      if (event.kind == RunEventKind::kSolved) {
        solved = Sum(solved, SolveHere(record.attempts.at(event.attempt).card,
                                       c.eps, event.steps, c.times)
                                 .work);
      }
    }
    EXPECT_EQ(record.attempts.size(), attempts);
    ExpectSameWork(record.charges.solve_work, solved);
    Nanoseconds phases{0};
    for (const Nanoseconds time : record.charges.phase_time) {
      phases += time;
    }
    EXPECT_EQ(phases, record.charges.wall_time);
    EXPECT_EQ(record.charges.wall_time,
              static_cast<std::int64_t>(stop + 2) * kTick);
  }
  // Safe points: request_started, selected, attempt_started, solved (N) in
  // each attempt and retry_scheduled; a cancellation at events 0 to 3 and 6
  // to 8 is seen at once, at 4 and 5 at retry_scheduled (6), at 9 to 11
  // never.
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
            (std::vector<RunEventKind>{RunEventKind::kRequestStarted,
                                       RunEventKind::kStopped,
                                       RunEventKind::kAssessed}));
  EXPECT_FALSE(result->selection.has_value());
  EXPECT_TRUE(result->attempts.empty());
  EXPECT_EQ(result->verdict.outcome, Outcome::kFailed);
  EXPECT_EQ(result->verdict.reason, FailureReason::kCancelled);
}

}  // namespace
}  // namespace imce
