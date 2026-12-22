// SPDX-License-Identifier: Apache-2.0
// Replaying a record reproduces strategy, steps and verdict bit-identically
// (acceptance A1).
//
// Replay.EveryFixture runs requests written here with RunOde() of
// engine.run, on the steady clock, on a clock that ticks once per reading
// and on a clock that advances with the work (driven by a step observer
// that the replay does not have): runs that retry, one met at the first
// attempt, an infeasible one, runs cancelled at each event of a retrying
// run, runs stopped or not by time budgets around its solves, one over a
// memory budget of one byte, and three requests refused as invalid. For
// each it makes the record, writes it, reads the text back (the same
// document, the same text), and checks the run record of the contract:
// present exactly when the run has a selection with a candidate, then a
// valid contract document (foundation.records) whose outcome, reason,
// chosen candidate, attempts, work and wall time are those of the result
// (names and ids written here), otherwise absent with its gap stated. It
// replays the record with the same cards and checks that the report finds
// every group identical and that the replayed OdeRunResult equals the
// original, every field and every counter compared here, doubles by their
// bits: the selection (filter decisions, every candidate, the weights and
// their source), the attempts (their solves' work, estimates with their
// differences, statuses, endpoints and samples, times), the events, the
// retry decision and predicted time, the verdict with the judgement and
// evidence of each target, and the charges (peak memory excepted, which the
// record documents as a measurement of the process); and that a refusal is
// replayed as the same refusal, code and message. It also checks that the
// fixtures reach every outcome they are written for, a cancellation as
// failed/cancelled. Replay.DetectsChanges changes one member of a stored
// record at a time and checks that the replay reports the difference in
// its group, and that peak memory alone is not one. Replay.Refusals checks
// the refusals of the record functions and of malformed records.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/records/contracts.h"
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/step.h"
#include "record_test_util.h"

namespace imce {
namespace {

using internal_engine_record_test::Bits;
using internal_engine_record_test::Canceller;
using internal_engine_record_test::Case;
using internal_engine_record_test::Drive;
using internal_engine_record_test::Member;
using internal_engine_record_test::Number;
using internal_engine_record_test::ObservationSet;
using internal_engine_record_test::OdeCards;
using internal_engine_record_test::ReadJson;
using internal_engine_record_test::RetryTolerance;
using internal_engine_record_test::TestProvenance;
using internal_engine_record_test::TickingClock;
using internal_engine_record_test::ValueText;
using internal_engine_record_test::Without;
using internal_engine_record_test::WithValue;
using internal_engine_record_test::WorkClock;

constexpr Nanoseconds kTick{1000000};  // 1 ms per reading
constexpr Nanoseconds kPerStep{1000};  // 1 us per accepted step

struct Fixture {
  Case c;
  Drive drive = Drive::kSteady;
  std::optional<std::uint64_t> cancel_at;
};

// A request run with RunOde(), its record and the record's text.
struct Ran {
  Result<OdeRunResult> result = Status(ErrorCode::kInternal, "not run");
  Json record;
  std::string text;
};

Ran RunAndRecord(const std::vector<MethodCard>& cards, const Fixture& f) {
  TickingClock ticking(kTick);
  WorkClock work(kPerStep);
  Canceller canceller;
  canceller.at = f.cancel_at;
  RunControl control;
  control.cancellation = &canceller.cancellation;
  control.sink = {&Canceller::Notify, &canceller};
  if (f.drive == Drive::kTicking) {
    control.clock = &ticking;
  } else if (f.drive == Drive::kWork) {
    control.clock = &work.clock;
    control.step_observer = {&WorkClock::Notify, &work};
  }
  const OdeRunRequest request = f.c.Request();
  Ran ran;
  ran.result = RunOde(cards, request, control);
  Result<Json> record =
      ran.result.ok() ? MakeRunRecord(f.c.name, TestProvenance(), cards,
                                      request, *ran.result)
                      : MakeRefusedRecord(f.c.name, TestProvenance(), cards,
                                          request, ran.result.status());
  EXPECT_TRUE(record.ok()) << f.c.name << ": " << record.status().message();
  if (!record.ok()) {
    return ran;
  }
  ran.record = std::move(record).value();
  const Result<std::string> text = WriteRunRecord(ran.record);
  EXPECT_TRUE(text.ok()) << f.c.name;
  ran.text = text.ok() ? *text : std::string();
  return ran;
}

void ExpectSameDoubles(const std::vector<double>& a,
                       const std::vector<double>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(Bits(a[i]), Bits(b[i])) << i;
  }
}

void ExpectSameOptional(const std::optional<double>& a,
                        const std::optional<double>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    EXPECT_EQ(Bits(*a), Bits(*b));
  }
}

void ExpectSameCounts(const OdeWorkCounts& a, const OdeWorkCounts& b) {
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.nonlinear_solves, b.nonlinear_solves);
  EXPECT_EQ(a.newton_iterations, b.newton_iterations);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
}

void ExpectSameCounts(const std::optional<OdeWorkCounts>& a,
                      const std::optional<OdeWorkCounts>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    ExpectSameCounts(*a, *b);
  }
}

void ExpectSameTimeWork(const TimeWork& a, const TimeWork& b) {
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rejected_steps, b.rejected_steps);
  EXPECT_EQ(a.failed_steps, b.failed_steps);
  EXPECT_EQ(a.algebra.residual_evaluations, b.algebra.residual_evaluations);
  EXPECT_EQ(a.algebra.jacobian_evaluations, b.algebra.jacobian_evaluations);
  EXPECT_EQ(a.algebra.linear_solves, b.algebra.linear_solves);
  EXPECT_EQ(a.algebra.linear_unknowns, b.algebra.linear_unknowns);
  EXPECT_EQ(a.algebra.newton_iterations, b.algebra.newton_iterations);
  EXPECT_EQ(a.algebra.nonlinear_solves, b.algebra.nonlinear_solves);
  EXPECT_EQ(a.algebra.failed_nonlinear_solves,
            b.algebra.failed_nonlinear_solves);
}

void ExpectSameObserveWork(const ObserveWork& a, const ObserveWork& b) {
  EXPECT_EQ(a.values_read, b.values_read);
  EXPECT_EQ(a.samples, b.samples);
  EXPECT_EQ(a.calls, b.calls);
  EXPECT_EQ(a.failed_calls, b.failed_calls);
}

void ExpectSameEstimateWork(const EstimateWork& a, const EstimateWork& b) {
  EXPECT_EQ(a.observations, b.observations);
  EXPECT_EQ(a.observed_values, b.observed_values);
  EXPECT_EQ(a.assessments, b.assessments);
  EXPECT_EQ(a.unavailable, b.unavailable);
}

void ExpectSameCandidate(const OdeCandidate& x, const OdeCandidate& y) {
  EXPECT_EQ(x.card, y.card);
  EXPECT_EQ(x.card_index, y.card_index);
  EXPECT_EQ(x.estimator, y.estimator);
  EXPECT_EQ(x.coarse_steps, y.coarse_steps);
  EXPECT_EQ(Bits(x.step_over_scale), Bits(y.step_over_scale));
  EXPECT_EQ(x.regime, y.regime);
  ExpectSameDoubles(x.predicted_estimates, y.predicted_estimates);
  ExpectSameCounts(x.predicted_work, y.predicted_work);
  EXPECT_EQ(Bits(x.weighted_work), Bits(y.weighted_work));
  EXPECT_EQ(x.exclusion, y.exclusion);
}

// The strategy: the selection with every decision and candidate, and the
// retry.
void ExpectSameStrategy(const OdeRunResult& a, const OdeRunResult& b) {
  ASSERT_EQ(a.selection.has_value(), b.selection.has_value());
  if (a.selection.has_value() && b.selection.has_value()) {
    const OdeSelection& x = *a.selection;
    const OdeSelection& y = *b.selection;
    ASSERT_EQ(x.filter.size(), y.filter.size());
    for (std::size_t i = 0; i < x.filter.size(); ++i) {
      EXPECT_EQ(x.filter[i].card, y.filter[i].card);
      EXPECT_EQ(x.filter[i].reason, y.filter[i].reason);
      EXPECT_EQ(x.filter[i].explanation, y.filter[i].explanation);
      EXPECT_EQ(x.filter[i].first_applicable_steps,
                y.filter[i].first_applicable_steps);
    }
    ASSERT_EQ(x.candidates.size(), y.candidates.size());
    for (std::size_t i = 0; i < x.candidates.size(); ++i) {
      ExpectSameCandidate(x.candidates[i], y.candidates[i]);
    }
    EXPECT_EQ(x.chosen, y.chosen);
    EXPECT_EQ(Bits(x.weights.rhs_evaluations), Bits(y.weights.rhs_evaluations));
    EXPECT_EQ(Bits(x.weights.jacobian_evaluations),
              Bits(y.weights.jacobian_evaluations));
    EXPECT_EQ(Bits(x.weights.linear_solves), Bits(y.weights.linear_solves));
    EXPECT_EQ(x.weights_source, y.weights_source);
  }
  EXPECT_EQ(a.retry, b.retry);
  EXPECT_EQ(a.retry_predicted_time, b.retry_predicted_time);
}

void ExpectSameEvents(const std::vector<RunEvent>& a,
                      const std::vector<RunEvent>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].sequence, b[i].sequence) << i;
    EXPECT_EQ(a[i].kind, b[i].kind) << i;
    EXPECT_EQ(a[i].attempt, b[i].attempt) << i;
    EXPECT_EQ(a[i].elapsed, b[i].elapsed) << i;
    EXPECT_EQ(a[i].steps, b[i].steps) << i;
    EXPECT_EQ(a[i].state, b[i].state) << i;
    EXPECT_EQ(a[i].outcome, b[i].outcome) << i;
    EXPECT_EQ(a[i].reason, b[i].reason) << i;
  }
}

void ExpectSameAttempt(const OdeAttempt& x, const OdeAttempt& y) {
  EXPECT_EQ(x.candidate, y.candidate);
  EXPECT_EQ(x.card, y.card);
  EXPECT_EQ(x.coarse_steps, y.coarse_steps);
  ExpectSameCounts(x.coarse_work, y.coarse_work);
  ExpectSameCounts(x.fine_work, y.fine_work);
  ExpectSameTimeWork(x.time_work, y.time_work);
  ExpectSameObserveWork(x.observe_work, y.observe_work);
  ExpectSameEstimateWork(x.estimate_work, y.estimate_work);
  ASSERT_EQ(x.estimates.size(), y.estimates.size());
  for (std::size_t t = 0; t < x.estimates.size(); ++t) {
    const ErrorAssessment& ex = x.estimates[t].assessment;
    const ErrorAssessment& ey = y.estimates[t].assessment;
    EXPECT_EQ(ex.reason(), ey.reason());
    ExpectSameOptional(ex.estimate(), ey.estimate());
    ExpectSameOptional(ex.difference(), ey.difference());
  }
  EXPECT_EQ(x.solve_status.code(), y.solve_status.code());
  EXPECT_EQ(x.solve_status.message(), y.solve_status.message());
  ExpectSameOptional(x.endpoint, y.endpoint);
  ExpectSameDoubles(x.samples, y.samples);
  EXPECT_EQ(x.time, y.time);
}

// The steps: the events and every attempt with its solves.
void ExpectSameSteps(const OdeRunResult& a, const OdeRunResult& b) {
  ExpectSameEvents(a.events, b.events);
  ASSERT_EQ(a.attempts.size(), b.attempts.size());
  for (std::size_t i = 0; i < a.attempts.size(); ++i) {
    ExpectSameAttempt(a.attempts[i], b.attempts[i]);
  }
}

void ExpectSameVerdict(const OdeRunResult& a, const OdeRunResult& b) {
  EXPECT_EQ(a.state, b.state);
  EXPECT_EQ(a.verdict.outcome, b.verdict.outcome);
  EXPECT_EQ(a.verdict.reason, b.verdict.reason);
  ASSERT_EQ(a.first_verdict.has_value(), b.first_verdict.has_value());
  if (a.first_verdict.has_value() && b.first_verdict.has_value()) {
    EXPECT_EQ(a.first_verdict->outcome, b.first_verdict->outcome);
    EXPECT_EQ(a.first_verdict->reason, b.first_verdict->reason);
  }
  ASSERT_EQ(a.evidence.size(), b.evidence.size());
  for (std::size_t t = 0; t < a.evidence.size(); ++t) {
    EXPECT_EQ(Bits(a.evidence[t].tolerance), Bits(b.evidence[t].tolerance));
    EXPECT_EQ(a.evidence[t].evidence_class, b.evidence[t].evidence_class);
    EXPECT_EQ(a.evidence[t].applicable, b.evidence[t].applicable);
    ExpectSameOptional(a.evidence[t].estimate, b.evidence[t].estimate);
  }
  ASSERT_EQ(a.qoi_verdicts.size(), b.qoi_verdicts.size());
  for (std::size_t t = 0; t < a.qoi_verdicts.size(); ++t) {
    EXPECT_EQ(a.qoi_verdicts[t].finding, b.qoi_verdicts[t].finding);
    EXPECT_EQ(a.qoi_verdicts[t].met, b.qoi_verdicts[t].met);
  }
}

void ExpectSameCost(const RunCharges& a, const RunCharges& b) {
  for (std::size_t p = 0; p < kRunPhases; ++p) {
    EXPECT_EQ(a.phase_time[p], b.phase_time[p]) << p;
  }
  EXPECT_EQ(a.wall_time, b.wall_time);
  ExpectSameTimeWork(a.time_work, b.time_work);
  ExpectSameObserveWork(a.observe_work, b.observe_work);
  ExpectSameCounts(a.solve_work, b.solve_work);
  ExpectSameEstimateWork(a.estimate_work, b.estimate_work);
  EXPECT_EQ(Bits(a.weighted_work), Bits(b.weighted_work));
}

// Names written here (error-and-cost.md, ADR 0005).
std::string OutcomeText(Outcome outcome) {
  switch (outcome) {
    case Outcome::kTargetMet:
      return "target_met";
    case Outcome::kTargetMissed:
      return "target_missed";
    case Outcome::kBudgetExceeded:
      return "budget_exceeded";
    case Outcome::kInfeasible:
      return "infeasible";
    case Outcome::kAssessmentUnavailable:
      return "assessment_unavailable";
    case Outcome::kFailed:
      return "failed";
  }
  return "?";
}

std::string ReasonText(FailureReason reason) {
  switch (reason) {
    case FailureReason::kNone:
      return "none";
    case FailureReason::kCancelled:
      return "cancelled";
    case FailureReason::kInvalidRequest:
      return "invalid_request";
    case FailureReason::kSolverFailure:
      return "solver_failure";
    case FailureReason::kInternalError:
      return "internal_error";
  }
  return "?";
}

std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

// The contract counts of kernels.time work (ADR 0005), the scalar model
// having one unknown.
void ExpectContractWork(const Json& work, const TimeWork& w) {
  EXPECT_EQ(Number(Member(work, "rhs_evaluations")),
            static_cast<double>(w.rhs_evaluations));
  EXPECT_EQ(Number(Member(work, "jacobian_evaluations")),
            static_cast<double>(w.jacobian_evaluations));
  EXPECT_EQ(Number(Member(work, "nonlinear_solves")),
            static_cast<double>(w.algebra.nonlinear_solves));
  EXPECT_EQ(Number(Member(work, "nonlinear_iterations")),
            static_cast<double>(w.algebra.newton_iterations));
  EXPECT_EQ(Number(Member(work, "linear_solves")),
            static_cast<double>(w.algebra.linear_solves));
  EXPECT_EQ(Number(Member(work, "unknowns_times_steps")),
            static_cast<double>(w.steps));
}

// The status of attempt i: cancelled or stopped by the budget when the
// request stopped inside it (before it was estimated), failed when a solve
// failed or did not finish, else completed.
std::string ExpectedStatus(const OdeRunResult& r, std::size_t i) {
  const OdeAttempt& a = r.attempts[i];
  const bool inside =
      i + 1 == r.attempts.size() && a.solve_status.ok() && a.estimates.empty();
  if (inside && r.state == RunState::kCancelled) {
    return "cancelled";
  }
  if (inside && r.state == RunState::kStoppedByBudget) {
    return "stopped_by_budget";
  }
  if (!a.solve_status.ok() || !a.fine_work.has_value()) {
    return "failed";
  }
  return "completed";
}

// Whether contract 0.1.0 represents the run: a selection with a candidate,
// and no cancellation after an attempt that ended (at retry_scheduled).
bool Representable(const Ran& ran) {
  if (!ran.result.ok() || !ran.result->selection.has_value() ||
      ran.result->selection->candidates.empty()) {
    return false;
  }
  const OdeRunResult& r = *ran.result;
  return r.state != RunState::kCancelled || r.attempts.empty() ||
         r.attempts.back().estimates.empty();
}

void ExpectContractAttempts(const Json& attempts, const OdeRunResult& r) {
  ASSERT_EQ(attempts.size(), r.attempts.size());
  for (std::size_t i = 0; i < r.attempts.size(); ++i) {
    const Json& attempt = Element(attempts, i);
    const OdeAttempt& a = r.attempts[i];
    EXPECT_EQ(Text(Member(attempt, "candidate")),
              "c" + std::to_string(a.candidate));
    EXPECT_EQ(Text(Member(attempt, "status")), ExpectedStatus(r, i));
    EXPECT_EQ(Number(Member(attempt, "accepted_steps")),
              static_cast<double>(a.time_work.steps));
    EXPECT_EQ(Number(Member(attempt, "rejected_steps")),
              static_cast<double>(a.time_work.rejected_steps));
    ExpectContractWork(Member(attempt, "work"), a.time_work);
  }
}

// One QoI assessment per target when RunOde() judged estimates (the
// request completed and its last attempt was estimated), else none.
void ExpectContractAssessment(const Json& assessment, const OdeRunResult& r) {
  EXPECT_EQ(Text(Member(assessment, "outcome")),
            OutcomeText(r.verdict.outcome));
  if (r.verdict.outcome == Outcome::kFailed) {
    EXPECT_EQ(Text(Member(assessment, "reason_code")),
              ReasonText(r.verdict.reason));
  }
  const bool assessed = r.state == RunState::kCompleted &&
                        !r.attempts.empty() &&
                        r.attempts.back().estimates.size() == r.evidence.size();
  const Json& qois = Member(assessment, "qois");
  ASSERT_EQ(qois.size(), assessed ? r.evidence.size() : 0U);
  for (std::size_t t = 0; t < qois.size(); ++t) {
    const Json& qoi = Element(qois, t);
    EXPECT_EQ(Text(Member(qoi, "qoi")), "q" + std::to_string(t));
    const std::optional<double>& estimate = r.evidence[t].estimate;
    if (estimate.has_value()) {
      EXPECT_EQ(Bits(Number(Member(qoi, "estimate"))), Bits(*estimate));
    } else {
      EXPECT_EQ(Member(qoi, "estimate").kind(), JsonKind::kNull);
    }
    const std::optional<bool>& met = r.qoi_verdicts[t].met;
    if (met.has_value()) {
      const Result<bool> stored = Member(qoi, "met").AsBool();
      ASSERT_TRUE(stored.ok());
      EXPECT_EQ(*stored, *met);
    } else {
      EXPECT_EQ(Member(qoi, "met").kind(), JsonKind::kNull);
    }
  }
}

void ExpectContractCost(const Json& cost, const OdeRunResult& r) {
  ExpectContractWork(Member(cost, "work"), r.charges.time_work);
  EXPECT_EQ(Bits(Number(Member(cost, "weighted_work"))),
            Bits(r.charges.weighted_work));
  // Seconds as std::chrono converts nanoseconds.
  const double seconds =
      std::chrono::duration<double>(r.charges.wall_time).count();
  EXPECT_EQ(Bits(Number(Member(Member(cost, "measured"), "wall_time_seconds"))),
            Bits(seconds));
}

// The run record of the contract: present exactly when contract 0.1.0
// represents the run, valid, and agreeing with the result.
void ExpectContractRecord(const Ran& ran) {
  const Json& document = Member(ran.record, "run_record");
  const Json& gap = Member(ran.record, "run_record_gap");
  if (!Representable(ran)) {
    EXPECT_EQ(document.kind(), JsonKind::kNull);
    EXPECT_FALSE(Text(gap).empty());
    return;
  }
  ASSERT_EQ(document.kind(), JsonKind::kObject) << Text(gap);
  EXPECT_EQ(gap.kind(), JsonKind::kNull);
  const Result<std::string> text = WriteJson(document);
  ASSERT_TRUE(text.ok());
  const Result<ContractDocument> valid = ReadContractDocument(*text);
  ASSERT_TRUE(valid.ok()) << valid.status().message();
  EXPECT_EQ(valid->kind, ContractKind::kRunRecord);
  const OdeRunResult& r = *ran.result;
  ExpectContractAssessment(Member(document, "assessment"), r);
  const Json& chosen = Member(Member(document, "selection"), "chosen");
  if (r.selection.has_value() && r.selection->chosen.has_value()) {
    EXPECT_EQ(Text(chosen), "c" + std::to_string(*r.selection->chosen));
  } else {
    EXPECT_EQ(chosen.kind(), JsonKind::kNull);
  }
  ExpectContractAttempts(Member(document, "attempts"), r);
  ExpectContractCost(Member(document, "cost"), r);
}

// The event at which a cancellation requested at event k is seen: the
// first safe point of the uncancelled run from k on (`request_started`,
// `selected`, `attempt_started`, `solved` with N steps, `retry_scheduled`),
// if any.
std::optional<RunEvent> SeenAt(const OdeRunResult& reference, std::uint64_t k) {
  for (const RunEvent& e : reference.events) {
    const bool coarse = e.kind == RunEventKind::kSolved &&
                        e.attempt < reference.attempts.size() &&
                        e.steps == reference.attempts[e.attempt].coarse_steps;
    const bool safe = e.kind == RunEventKind::kRequestStarted ||
                      e.kind == RunEventKind::kSelected ||
                      e.kind == RunEventKind::kAttemptStarted || coarse ||
                      e.kind == RunEventKind::kRetryScheduled;
    if (e.sequence >= k && safe) {
      return e;
    }
  }
  return std::nullopt;
}

// A cancellation stops the request at the safe point that sees it, as
// failed/cancelled; one requested after the last safe point does not.
void ExpectCancellation(const OdeRunResult& reference, std::uint64_t k,
                        const OdeRunResult& r) {
  const std::optional<RunEvent> seen = SeenAt(reference, k);
  if (!seen.has_value()) {
    EXPECT_NE(r.state, RunState::kCancelled);
    return;
  }
  EXPECT_EQ(r.state, RunState::kCancelled);
  EXPECT_EQ(r.verdict.outcome, Outcome::kFailed);
  EXPECT_EQ(r.verdict.reason, FailureReason::kCancelled);
  ASSERT_GT(r.events.size(), seen->sequence + 1);
  EXPECT_EQ(r.events[seen->sequence].kind, seen->kind);
  EXPECT_EQ(r.events[seen->sequence + 1].kind, RunEventKind::kStopped);
}

// The fixtures, each with what it is written to reach.
std::vector<Fixture> Fixtures(const std::vector<MethodCard>& cards) {
  const double endpoint = RetryTolerance(cards, SelectQoi::kEndpoint);
  const double sampled = RetryTolerance(cards, SelectQoi::kSampledMax);
  const std::vector<double> times = ObservationSet();
  std::vector<Fixture> made;
  auto add = [&](std::string name, std::vector<SelectTarget> targets,
                 Drive drive) -> Fixture& {
    Fixture f;
    f.c.name = std::move(name);
    f.c.times = times;
    f.c.targets = std::move(targets);
    f.drive = drive;
    made.push_back(std::move(f));
    return made.back();
  };
  add("retry.endpoint.ticking", {{SelectQoi::kEndpoint, endpoint}},
      Drive::kTicking);
  add("retry.endpoint.steady", {{SelectQoi::kEndpoint, endpoint}},
      Drive::kSteady);
  add("retry.sampled.steady", {{SelectQoi::kSampledMax, sampled}},
      Drive::kSteady);
  // The joint request of engine.run's charges test, met without retry.
  add("met.joint.steady",
      {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kSampledMax, 1e-2}},
      Drive::kSteady);
  add("infeasible", {{SelectQoi::kEndpoint, 1e-300}}, Drive::kSteady);
  for (std::uint64_t k = 0; k < 12; ++k) {
    add("cancel.ticking." + std::to_string(k),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kTicking)
        .cancel_at = k;
  }
  for (const std::uint64_t k : {std::uint64_t{0}, std::uint64_t{3}}) {
    add("cancel.steady." + std::to_string(k),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
        .cancel_at = k;
  }
  // Budgets around the solves of the retrying run on the work clock: the
  // first solve takes 10 us, the second 20 us, the retry's 20 and 40 us.
  for (const double us : {5.0, 10.0, 25.0, 30.0, 60.0, 89.0, 90.0, 200.0}) {
    add("budget.work." + std::to_string(static_cast<int>(us)),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kWork)
        .c.budget_seconds = us * 1e-6;
  }
  // Budgets of 5.5, 10 and 13 ticks on the ticking clock (engine.run's
  // charges test): no retry; a retry stopped at its attempt_started; a
  // retry that runs.
  for (const double ticks : {5.5, 10.0, 13.0}) {
    add("budget.ticking." + std::to_string(ticks),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kTicking)
        .c.budget_seconds = ticks * 1e-3;
  }
  add("memory.one_byte", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.memory_bytes = 1;
  add("refused.budget", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.budget_seconds = 0.0;
  add("refused.devices", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.devices.clear();
  // A request that is a valid problem specification (two QoIs with
  // distinct ids) and that engine.run refuses (each QoI at most once).
  add("refused.duplicate",
      {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kEndpoint, 1e-2}},
      Drive::kSteady);
  return made;
}

// What the fixture reached: the outcome's name (with the reason of a
// failure), or `refused`.
std::string Reached(const Ran& ran) {
  if (!ran.result.ok()) {
    return "refused";
  }
  std::string reached = OutcomeText(ran.result->verdict.outcome);
  if (ran.result->verdict.outcome == Outcome::kFailed) {
    reached += "/" + ReasonText(ran.result->verdict.reason);
  }
  if (ran.result->state == RunState::kStoppedByBudget) {
    reached += "/stopped";
  }
  if (ran.result->attempts.size() == 2) {
    reached += "/retried";
  }
  return reached;
}

// The replay of a refused request is the same refusal.
void ExpectSameRefusal(const Ran& ran, const ReplayReport& report) {
  EXPECT_FALSE(report.result.has_value());
  const Json& refusal = Member(report.replayed, "refusal");
  ASSERT_EQ(refusal.kind(), JsonKind::kObject);
  EXPECT_EQ(Text(Member(refusal, "code")),
            std::string(ErrorCodeName(ran.result.status().code())));
  EXPECT_EQ(Text(Member(refusal, "message")),
            std::string(ran.result.status().message()));
  EXPECT_EQ(Member(report.replayed, "run").kind(), JsonKind::kNull);
}

TEST(Replay, EveryFixture) {
  const std::vector<MethodCard> cards = OdeCards();
  ASSERT_FALSE(cards.empty());
  std::set<std::string> reached;
  std::size_t refused = 0;
  std::size_t contract_records = 0;
  std::size_t cancelled = 0;
  // The uncancelled runs the cancellations are requested in.
  std::map<Drive, OdeRunResult> references;
  for (const Fixture& f : Fixtures(cards)) {
    SCOPED_TRACE(f.c.name);
    const Ran ran = RunAndRecord(cards, f);
    ASSERT_FALSE(ran.text.empty());
    reached.insert(Reached(ran));
    refused += ran.result.ok() ? 0 : 1;
    // The refused fixtures are refused as invalid, the others run.
    EXPECT_EQ(ran.result.ok(), f.c.name.rfind("refused.", 0) != 0);
    if (!ran.result.ok()) {
      EXPECT_EQ(ran.result.status().code(), ErrorCode::kInvalidArgument);
    }
    if (f.c.name.starts_with("retry.endpoint.") && ran.result.ok()) {
      references[f.drive] = *ran.result;
    }
    if (f.cancel_at.has_value()) {
      ASSERT_TRUE(ran.result.ok());
      ASSERT_EQ(references.count(f.drive), 1U);
      ExpectCancellation(references[f.drive], *f.cancel_at, *ran.result);
      cancelled += ran.result->state == RunState::kCancelled ? 1 : 0;
    }
    ExpectContractRecord(ran);
    contract_records +=
        Member(ran.record, "run_record").kind() == JsonKind::kObject ? 1 : 0;
    // Persistence: the text reads back as the same document and text.
    const Result<Json> read = ReadRunRecord(ran.text);
    ASSERT_TRUE(read.ok()) << read.status().message();
    EXPECT_TRUE(read->Equals(ran.record));
    const Result<std::string> again = WriteRunRecord(*read);
    ASSERT_TRUE(again.ok());
    EXPECT_EQ(*again, ran.text);
    // Replay of the stored text.
    const Result<ReplayReport> report = ReplayRunRecord(cards, *read);
    ASSERT_TRUE(report.ok()) << report.status().message();
    EXPECT_TRUE(report->strategy_identical);
    EXPECT_TRUE(report->steps_identical);
    EXPECT_TRUE(report->verdict_identical);
    EXPECT_TRUE(report->cost_identical);
    EXPECT_TRUE(report->contract_identical);
    EXPECT_TRUE(report->identical());
    EXPECT_TRUE(report->differences.empty()) << report->differences.front();
    ASSERT_EQ(report->result.has_value(), ran.result.ok());
    if (!ran.result.ok()) {
      ExpectSameRefusal(ran, *report);
      continue;
    }
    if (!report->result.has_value()) {
      continue;  // reported by the ASSERT_EQ above
    }
    const OdeRunResult& replayed = *report->result;
    ExpectSameStrategy(*ran.result, replayed);
    ExpectSameSteps(*ran.result, replayed);
    ExpectSameVerdict(*ran.result, replayed);
    ExpectSameCost(ran.result->charges, replayed.charges);
  }
  // The fixtures reach what they are written for.
  EXPECT_EQ(refused, 3U);
  EXPECT_GE(cancelled, 10U);
  EXPECT_GE(contract_records, 25U);
  for (const std::string expected :
       {"target_met", "target_met/retried", "target_missed", "infeasible",
        "failed/cancelled", "budget_exceeded", "budget_exceeded/stopped",
        "budget_exceeded/stopped/retried"}) {
    EXPECT_TRUE(reached.count(expected) == 1) << expected;
  }
}

// Replaces the last occurrence of `from` before `anchor` in `text`.
std::string ChangedBefore(std::string text, std::string_view anchor,
                          std::string_view from, std::string_view to) {
  const std::size_t at = text.find(anchor);
  EXPECT_NE(at, std::string::npos) << anchor;
  const std::size_t where = text.rfind(from, at);
  EXPECT_NE(where, std::string::npos) << from;
  if (where != std::string::npos) {
    text.replace(where, from.size(), to);
  }
  return text;
}

// Replaces the first occurrence of `from` after `anchor` in `text`.
std::string Changed(std::string text, std::string_view anchor,
                    std::string_view from, std::string_view to) {
  const std::size_t at = text.find(anchor);
  EXPECT_NE(at, std::string::npos) << anchor;
  const std::size_t where = text.find(from, at);
  EXPECT_NE(where, std::string::npos) << from;
  if (where != std::string::npos) {
    text.replace(where, from.size(), to);
  }
  return text;
}

Ran RetryingRun(const std::vector<MethodCard>& cards) {
  Fixture f;
  f.c.name = "retry.endpoint.ticking";
  f.c.times = ObservationSet();
  f.c.targets = {
      {SelectQoi::kEndpoint, RetryTolerance(cards, SelectQoi::kEndpoint)}};
  f.drive = Drive::kTicking;
  return RunAndRecord(cards, f);
}

TEST(Replay, DetectsChanges) {
  const std::vector<MethodCard> cards = OdeCards();
  const Ran ran = RetryingRun(cards);
  ASSERT_TRUE(ran.result.ok());
  ASSERT_EQ(ran.result->attempts.size(), 2U);
  ASSERT_EQ(ran.result->verdict.outcome, Outcome::kTargetMet);
  const std::string n_text =
      std::to_string(ran.result->attempts[1].coarse_steps);
  struct Change {
    std::string what;
    std::string text;
    bool strategy, steps, verdict, cost, contract;
  };
  const Change changes[] = {
      {"the verdict",
       Changed(ran.text, R"("first_verdict":)", R"("outcome":"target_met")",
               R"("outcome":"target_missed")"),
       true, true, false, true, true},
      {"the retry decision",
       Changed(ran.text, R"("retry":)", R"("scheduled")", R"("no_candidate")"),
       false, true, true, true, true},
      {"the steps of the retry",
       Changed(ran.text, R"("kind":"retry_scheduled")", R"("steps":)" + n_text,
               R"("steps":)" + n_text + "1"),
       true, false, true, true, true},
      // The time of an event: the replay's clock returns it, so the
      // replayed event has it too, and the time charged to the phases no
      // longer agrees with the stored charges and run record.
      {"the time of an event",
       Changed(ran.text, R"("events":[)", R"("elapsed_ns":1000000,)",
               R"("elapsed_ns":1000001,)"),
       true, true, true, false, false},
      {"the charged work",
       Changed(ran.text, R"("charges":)", R"("weighted_work":)",
               R"("weighted_work":1)"),
       true, true, true, false, true},
      {"the work of the run record",
       Changed(ran.text, R"("run_record":)", R"("weighted_work":)",
               R"("weighted_work":1)"),
       true, true, true, true, false},
      // Peak memory is not compared, in the charges or the run record.
      {"peak memory",
       Changed(ran.text, R"("charges":)", R"("peak_memory_bytes":)",
               R"("peak_memory_bytes":1)"),
       true, true, true, true, true},
      {"peak memory of the run record",
       Changed(ran.text, R"("measured":)", R"("peak_memory_bytes":)",
               R"("peak_memory_bytes":1)"),
       true, true, true, true, true},
  };
  for (const Change& change : changes) {
    ASSERT_NE(change.text, ran.text) << change.what;
    const Result<Json> read = ReadRunRecord(change.text);
    ASSERT_TRUE(read.ok()) << change.what << ": " << read.status().message();
    const Result<ReplayReport> report = ReplayRunRecord(cards, *read);
    ASSERT_TRUE(report.ok()) << report.status().message();
    EXPECT_EQ(report->strategy_identical, change.strategy) << change.what;
    EXPECT_EQ(report->steps_identical, change.steps) << change.what;
    EXPECT_EQ(report->verdict_identical, change.verdict) << change.what;
    EXPECT_EQ(report->cost_identical, change.cost) << change.what;
    EXPECT_EQ(report->contract_identical, change.contract) << change.what;
    EXPECT_EQ(report->identical(), change.strategy && change.steps &&
                                       change.verdict && change.cost &&
                                       change.contract);
  }
}

TEST(Replay, Refusals) {
  const std::vector<MethodCard> cards = OdeCards();
  const Ran ran = RetryingRun(cards);
  ASSERT_TRUE(ran.result.ok());
  // Other cards than the record's.
  const std::span<const MethodCard> fewer(cards.data(), cards.size() - 1);
  EXPECT_EQ(ReplayRunRecord(fewer, ran.record).status().code(),
            ErrorCode::kInvalidArgument);
  // Another version: of the record and of its run record.
  std::string other_version = ran.text;
  const std::size_t last = other_version.rfind(R"("version":"0.1.0")");
  ASSERT_NE(last, std::string::npos);
  other_version.replace(last, 17, R"("version":"0.2.0")");
  EXPECT_EQ(ReadRunRecord(other_version).status().code(), ErrorCode::kVersion);
  EXPECT_EQ(ReadRunRecord(ChangedBefore(ran.text, R"("run_record_gap":)",
                                        R"("version":"0.1.0")",
                                        R"("version":"0.2.0")"))
                .status()
                .code(),
            ErrorCode::kVersion);
  ASSERT_TRUE(ran.result->retry_predicted_time.has_value());
  const std::string predicted =
      R"("retry_predicted_time_ns":)" +
      std::to_string(
          ran.result->retry_predicted_time.value_or(Nanoseconds(0)).count());
  // A valid method card in place of the run record.
  const Result<std::string> card = WriteJson(ReadJson(
      "contracts/fixtures/0.1.0/valid/method_card/forward_euler.json"));
  ASSERT_TRUE(card.ok());
  // Malformed records, each one change: another format, a member renamed,
  // names outside their enumerations, an integer out of its range, a wrong
  // kind, a missing member, an unknown error code, per-target arrays of
  // another length, another contract as run record, integers of the record
  // and of the run record that are not integers as written (ADR 0005), a
  // run record that breaks its contract, an attempt without its candidate,
  // and text that is not JSON.
  const std::string malformed[] = {
      Changed(ran.text, R"("format":)", "imce.engine", "imce.other"),
      Changed(ran.text, R"("run":)", R"("retry":)", R"("retries":)"),
      Changed(ran.text, R"("run":)", R"("retry":"scheduled")",
              R"("retry":"bogus")"),
      Changed(ran.text, R"("first_verdict":)", R"("outcome":"target_met")",
              R"("outcome":"bogus")"),
      Changed(ran.text, R"("run":)", predicted,
              R"("retry_predicted_time_ns":9223372036854775808)"),
      Changed(ran.text, R"("charges":)", R"("wall_time_ns":)",
              R"("wall_time_ns":-)"),
      WithValue(ran.text, R"("attempts":[{)", "weighted_work", R"("x")"),
      Without(ran.text, R"("charges":)", "wall_time_ns"),
      Changed(ran.text, R"("solve_status":)", R"("code":"ok")",
              R"("code":"bogus")"),
      WithValue(ran.text, R"("run":)", "qoi_verdicts", "[]"),
      WithValue(ran.text, R"("run":)", "evidence", "[]"),
      WithValue(ran.text, R"("run_record":)", "run_record", *card),
      WithValue(ran.text, R"("attempts":[{)", "coarse_steps",
                ValueText(ran.text, R"("attempts":[{)", "coarse_steps") +
                    ".00000000000000001"),
      WithValue(ran.text, R"("run_record":)", "accepted_steps",
                ValueText(ran.text, R"("run_record":)", "accepted_steps") +
                    ".00000000000000001"),
      Changed(ran.text, R"("run_record":)", R"("outcome":"target_met")",
              R"("outcome":"bogus")"),
      Changed(ran.text, R"("attempts":[{)", R"("candidate":)",
              R"("candidate":9999)"),
      "{",
  };
  for (const std::string& text : malformed) {
    EXPECT_NE(text, ran.text);
    EXPECT_EQ(ReadRunRecord(text).status().code(), ErrorCode::kEncoding)
        << text.substr(0, 80);
  }
  // Per-target arrays of another length than the targets, each alone: an
  // attempt with an `estimated` event without its estimates, an attempt
  // with estimates but no `estimated` event, and a candidate predicting
  // two estimates for one target.
  ASSERT_EQ(ran.result->attempts[0].estimates.size(), 1U);
  const std::string lengths[] = {
      WithValue(ran.text, R"("attempts":[{)", "estimates", "[]"),
      Changed(ran.text, R"("events":[)", R"("kind":"estimated")",
              R"("kind":"solved")"),
      WithValue(ran.text, R"("candidates":[{)", "predicted_estimates",
                "[1.0,1.0]"),
  };
  for (const std::string& text : lengths) {
    EXPECT_NE(text, ran.text);
    const Result<Json> read = ReadRunRecord(text);
    EXPECT_EQ(read.status().code(), ErrorCode::kEncoding);
    EXPECT_NE(read.status().message().find("per-target array"),
              std::string_view::npos)
        << read.status().message();
  }
  // Integers of the record and of its run record not written as integer
  // literals (lead decision 2026-12-22), each alone: a fraction or an
  // exponent where the schema wants an integer is refused, the message
  // naming its pointer, also beyond 2^53 and at the int64 and uint64
  // bounds the schema names.
  struct Literal {
    std::string text;
    std::string where;
  };
  const Literal literals[] = {
      {WithValue(ran.text, R"("events":[)", "elapsed_ns",
                 ValueText(ran.text, R"("events":[)", "elapsed_ns") + ".0"),
       "/run/events/0/elapsed_ns"},
      {WithValue(
           ran.text, R"("attempts":[{)", "coarse_steps",
           ValueText(ran.text, R"("attempts":[{)", "coarse_steps") + ".0"),
       "/run/attempts/0/coarse_steps"},
      {WithValue(
           ran.text, R"("attempts":[{)", "coarse_steps",
           ValueText(ran.text, R"("attempts":[{)", "coarse_steps") + "e0"),
       "/run/attempts/0/coarse_steps"},
      {WithValue(ran.text, R"("attempts":[{)", "candidate",
                 ValueText(ran.text, R"("attempts":[{)", "candidate") + ".0"),
       "/run/attempts/0/candidate"},
      {WithValue(ran.text, R"("budget":)", "memory_bytes",
                 "9007199254740993.0"),
       "/request/budget/memory_bytes"},
      {WithValue(ran.text, R"("budget":)", "memory_bytes",
                 "18446744073709551615.0"),
       "/request/budget/memory_bytes"},
      {WithValue(ran.text, R"("charges":)", "wall_time_ns",
                 "9223372036854775807E0"),
       "/run/charges/wall_time_ns"},
      {WithValue(
           ran.text, R"("run_record":)", "accepted_steps",
           ValueText(ran.text, R"("run_record":)", "accepted_steps") + ".0"),
       "run_record/attempts/0/accepted_steps"},
      {WithValue(ran.text, R"("run_record":)", "steps",
                 ValueText(ran.text, R"("run_record":)", "steps") + "e0"),
       "run_record/selection/candidates/0/steps"},
  };
  for (const Literal& literal : literals) {
    EXPECT_NE(literal.text, ran.text) << literal.where;
    const Result<Json> read = ReadRunRecord(literal.text);
    EXPECT_EQ(read.status().code(), ErrorCode::kEncoding) << literal.where;
    EXPECT_NE(read.status().message().find(literal.where + ": integer literal"),
              std::string_view::npos)
        << literal.where << " / " << read.status().message();
  }
  // Written as integer literals, the same values are read exactly.
  const Result<Json> large = ReadRunRecord(
      WithValue(ran.text, R"("budget":)", "memory_bytes", "9007199254740993"));
  ASSERT_TRUE(large.ok()) << large.status().message();
  const Result<const Json*> request = large->Find("request");
  ASSERT_TRUE(request.ok());
  const Result<const Json*> budget = (*request)->Find("budget");
  ASSERT_TRUE(budget.ok());
  const Result<const Json*> memory = (*budget)->Find("memory_bytes");
  ASSERT_TRUE(memory.ok());
  const Result<std::uint64_t> exact = (*memory)->AsUint64();
  ASSERT_TRUE(exact.ok());
  EXPECT_EQ(*exact, 9007199254740993ULL);
  // A number the schema wants as a number may have a fraction or an
  // exponent.
  const Result<Json> number = ReadRunRecord(
      WithValue(ran.text, R"("charges":)", "weighted_work", "1.0e0"));
  EXPECT_TRUE(number.ok()) << number.status().message();
  // The record functions: a bad id, a bad provenance, a refusal that is
  // not one of the request.
  Fixture f;
  f.c.name = "x";
  f.c.targets = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeRunRequest valid = f.c.Request();
  EXPECT_EQ(MakeRunRecord("a b", TestProvenance(), cards, valid, *ran.result)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeRunRecord("a", {"v", "not-a-commit"}, cards, valid, *ran.result)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  for (const ErrorCode code :
       {ErrorCode::kOverflow, ErrorCode::kInternal, ErrorCode::kAllocation}) {
    EXPECT_EQ(MakeRefusedRecord("a", TestProvenance(), cards, valid,
                                Status(code, "x"))
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(MakeRefusedRecord("a", TestProvenance(), cards, valid, Status::Ok())
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

}  // namespace
}  // namespace imce
