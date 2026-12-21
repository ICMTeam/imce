// SPDX-License-Identifier: Apache-2.0
#include "imce/engine/record/record.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/records/contracts.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/step.h"
#include "record_schema.h"

namespace imce {
namespace internal_engine_record {
namespace {

using internal_engine_record_schema::kRecordSchema;
using internal_engine_record_schema::kRecordSchemaId;

constexpr std::string_view kFormat = "imce.engine.record";
constexpr std::string_view kVersion = "0.1.0";
constexpr std::string_view kRowsVersion = "0.1.0";

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.record: out of memory");
}

Status Malformed(std::string_view what) {
  return Status(ErrorCode::kEncoding, what);
}

// ---------------------------------------------------------------- names

template <typename Enum, std::size_t N>
std::string_view NameIn(const std::array<std::string_view, N>& names,
                        Enum value) {
  const auto index = static_cast<std::size_t>(value);
  return index < N ? names[index] : std::string_view();
}

template <typename Enum, std::size_t N>
std::optional<Enum> ValueIn(const std::array<std::string_view, N>& names,
                            std::string_view name) {
  for (std::size_t i = 0; i < N; ++i) {
    if (names[i] == name) {
      return static_cast<Enum>(i);
    }
  }
  return std::nullopt;
}

constexpr std::array<std::string_view, 2> kModeNames = {"normal", "benchmark"};
constexpr std::array<std::string_view, 2> kQoiNames = {"endpoint",
                                                       "sampled_max"};
constexpr std::array<std::string_view, 7> kStateNames = {
    "completed",       "infeasible",     "stopped_by_budget", "cancelled",
    "invalid_request", "solver_failure", "internal_error"};
constexpr std::array<std::string_view, 4> kRetryNames = {
    "not_needed", "scheduled", "no_candidate", "over_budget"};
constexpr std::array<std::string_view, 9> kFindingNames = {
    "met_by_estimate",  "met_by_bound",     "met_by_reference",
    "estimate_exceeds", "bound_exceeds",    "error_exceeds",
    "not_applicable",   "cannot_establish", "not_assessed"};
constexpr std::array<std::string_view, 7> kUnavailableNames = {
    "none",
    "not_assessed",
    "no_order",
    "coarse_unstable",
    "fine_unstable",
    "non_finite_observation",
    "non_finite_estimate"};

// A name that is empty for a "none" enumerator, written as `none`.
std::string_view OrNone(std::string_view name, bool is_none) {
  return is_none ? std::string_view("none") : name;
}

// -------------------------------------------------------------- builder

// Builds JSON values; the first failure is kept and every later call does
// nothing, so a document is built without a check after every member.
class Builder {
 public:
  Json Object() { return Take(MakeJsonObject()); }
  Json Array() { return Take(MakeJsonArray()); }
  Json String(std::string_view text) { return Take(MakeJsonString(text)); }
  // A name of an enumeration; empty means a value outside it.
  Json Name(std::string_view name) {
    if (name.empty()) {
      Fail(Status(ErrorCode::kInvalidArgument,
                  "engine.record: a value is outside its enumeration"));
      return {};
    }
    return String(name);
  }
  Json Number(double value) {
    if (!std::isfinite(value)) {
      Fail(Status(ErrorCode::kInvalidArgument,
                  "engine.record: a number is not finite"));
      return {};
    }
    return Take(MakeJsonNumber(value));
  }
  Json OptionalNumber(const std::optional<double>& value) {
    return value.has_value() ? Number(*value) : Json::Null();
  }
  static Json Unsigned(std::uint64_t value) { return Json::Unsigned(value); }
  static Json Integer(std::int64_t value) { return Json::Integer(value); }
  static Json Bool(bool value) { return Json::Bool(value); }
  void Set(Json& object, std::string_view key, Json&& value) {
    if (status_.ok()) {
      Keep(object.Set(key, std::move(value)));
    }
  }
  void Append(Json& array, Json&& value) {
    if (status_.ok()) {
      Keep(array.Append(std::move(value)));
    }
  }
  void Fail(Status status) {
    if (status_.ok()) {
      status_ = std::move(status);
    }
  }
  [[nodiscard]] bool ok() const { return status_.ok(); }
  [[nodiscard]] Status TakeStatus() { return std::move(status_); }

 private:
  Json Take(Result<Json> made) {
    if (!made.ok()) {
      Fail(made.status());
      return {};
    }
    return std::move(made).value();
  }
  void Keep(Status status) {
    if (!status.ok()) {
      Fail(std::move(status));
    }
  }

  Status status_;
};

Json Numbers(Builder& b, std::span<const double> values) {
  Json array = b.Array();
  for (const double value : values) {
    b.Append(array, b.Number(value));
  }
  return array;
}

Json Strings(Builder& b, std::span<const std::string_view> values) {
  Json array = b.Array();
  for (const std::string_view value : values) {
    b.Append(array, b.String(value));
  }
  return array;
}

Json NanosecondsJson(Nanoseconds time) { return Json::Integer(time.count()); }

// --------------------------------------------------------- record parts

Json RequestJson(Builder& b, const OdeRunRequest& request) {
  Json model = b.Object();
  b.Set(model, "epsilon", b.Number(request.model.epsilon));
  b.Set(model, "initial_value", b.Number(request.model.initial_value));
  b.Set(model, "start", b.Number(request.model.start));
  b.Set(model, "end", b.Number(request.model.end));
  Json targets = b.Array();
  for (const SelectTarget& target : request.targets) {
    Json item = b.Object();
    b.Set(item, "qoi", b.Name(NameIn(kQoiNames, target.qoi)));
    b.Set(item, "tolerance", b.Number(target.tolerance));
    b.Append(targets, std::move(item));
  }
  Json budget = b.Object();
  b.Set(budget, "wall_time_seconds",
        b.Number(request.budget.wall_time_seconds));
  b.Set(budget, "memory_bytes", Json::Unsigned(request.budget.memory_bytes));
  Json made = b.Object();
  b.Set(made, "mode", b.Name(NameIn(kModeNames, request.mode)));
  b.Set(made, "model", std::move(model));
  b.Set(made, "devices", Strings(b, request.devices));
  b.Set(made, "targets", std::move(targets));
  b.Set(made, "sample_times", Numbers(b, request.sample_times));
  b.Set(made, "budget", std::move(budget));
  return made;
}

Json OdeWorkJson(Builder& b, const OdeWorkCounts& work) {
  Json made = b.Object();
  b.Set(made, "steps", Json::Unsigned(work.steps));
  b.Set(made, "rhs_evaluations", Json::Unsigned(work.rhs_evaluations));
  b.Set(made, "jacobian_evaluations",
        Json::Unsigned(work.jacobian_evaluations));
  b.Set(made, "nonlinear_solves", Json::Unsigned(work.nonlinear_solves));
  b.Set(made, "newton_iterations", Json::Unsigned(work.newton_iterations));
  b.Set(made, "linear_solves", Json::Unsigned(work.linear_solves));
  return made;
}

Json WeightsJson(Builder& b, const WorkWeights& weights) {
  Json made = b.Object();
  b.Set(made, "rhs_evaluations", b.Number(weights.rhs_evaluations));
  b.Set(made, "jacobian_evaluations", b.Number(weights.jacobian_evaluations));
  b.Set(made, "linear_solves", b.Number(weights.linear_solves));
  return made;
}

Json TimeWorkJson(Builder& b, const TimeWork& work) {
  Json algebra = b.Object();
  b.Set(algebra, "residual_evaluations",
        Json::Integer(work.algebra.residual_evaluations));
  b.Set(algebra, "jacobian_evaluations",
        Json::Integer(work.algebra.jacobian_evaluations));
  b.Set(algebra, "linear_solves", Json::Integer(work.algebra.linear_solves));
  b.Set(algebra, "linear_unknowns",
        Json::Integer(work.algebra.linear_unknowns));
  b.Set(algebra, "newton_iterations",
        Json::Integer(work.algebra.newton_iterations));
  b.Set(algebra, "nonlinear_solves",
        Json::Integer(work.algebra.nonlinear_solves));
  b.Set(algebra, "failed_nonlinear_solves",
        Json::Integer(work.algebra.failed_nonlinear_solves));
  Json made = b.Object();
  b.Set(made, "rhs_evaluations", Json::Integer(work.rhs_evaluations));
  b.Set(made, "jacobian_evaluations", Json::Integer(work.jacobian_evaluations));
  b.Set(made, "steps", Json::Integer(work.steps));
  b.Set(made, "rejected_steps", Json::Integer(work.rejected_steps));
  b.Set(made, "failed_steps", Json::Integer(work.failed_steps));
  b.Set(made, "algebra", std::move(algebra));
  return made;
}

Json ObserveWorkJson(Builder& b, const ObserveWork& work) {
  Json made = b.Object();
  b.Set(made, "values_read", Json::Unsigned(work.values_read));
  b.Set(made, "samples", Json::Unsigned(work.samples));
  b.Set(made, "calls", Json::Unsigned(work.calls));
  b.Set(made, "failed_calls", Json::Unsigned(work.failed_calls));
  return made;
}

Json EstimateWorkJson(Builder& b, const EstimateWork& work) {
  Json made = b.Object();
  b.Set(made, "observations", Json::Unsigned(work.observations));
  b.Set(made, "observed_values", Json::Unsigned(work.observed_values));
  b.Set(made, "assessments", Json::Unsigned(work.assessments));
  b.Set(made, "unavailable", Json::Unsigned(work.unavailable));
  return made;
}

Json CandidateJson(Builder& b, const OdeCandidate& candidate) {
  Json made = b.Object();
  b.Set(made, "card", b.String(candidate.card));
  b.Set(made, "card_index", Json::Unsigned(candidate.card_index));
  b.Set(made, "estimator", b.String(candidate.estimator));
  b.Set(made, "coarse_steps", Json::Unsigned(candidate.coarse_steps));
  b.Set(made, "step_over_scale", b.Number(candidate.step_over_scale));
  b.Set(made, "regime", Json::Unsigned(candidate.regime));
  b.Set(made, "predicted_estimates", Numbers(b, candidate.predicted_estimates));
  b.Set(made, "predicted_work", OdeWorkJson(b, candidate.predicted_work));
  b.Set(made, "weighted_work", b.Number(candidate.weighted_work));
  b.Set(made, "exclusion",
        b.Name(OrNone(SelectExclusionName(candidate.exclusion),
                      candidate.exclusion == SelectExclusion::kNone)));
  return made;
}

Json DecisionJson(Builder& b, const CardDecision& decision) {
  Json made = b.Object();
  b.Set(made, "card", b.String(decision.card));
  b.Set(made, "reason",
        b.Name(OrNone(CardFilterReasonName(decision.reason),
                      decision.reason == CardFilterReason::kAdmitted)));
  b.Set(made, "explanation", b.String(decision.explanation));
  b.Set(made, "first_applicable_steps",
        decision.first_applicable_steps.has_value()
            ? Json::Unsigned(*decision.first_applicable_steps)
            : Json::Null());
  return made;
}

Json SelectionJson(Builder& b, const OdeSelection& selection) {
  Json filter = b.Array();
  for (const CardDecision& decision : selection.filter) {
    b.Append(filter, DecisionJson(b, decision));
  }
  Json candidates = b.Array();
  for (const OdeCandidate& candidate : selection.candidates) {
    b.Append(candidates, CandidateJson(b, candidate));
  }
  Json made = b.Object();
  b.Set(made, "filter", std::move(filter));
  b.Set(made, "candidates", std::move(candidates));
  b.Set(made, "chosen",
        selection.chosen.has_value() ? Json::Unsigned(*selection.chosen)
                                     : Json::Null());
  b.Set(made, "weights", WeightsJson(b, selection.weights));
  b.Set(made, "weights_source", b.String(selection.weights_source));
  return made;
}

Json StatusJson(Builder& b, const Status& status) {
  Json made = b.Object();
  b.Set(made, "code", b.String(ErrorCodeName(status.code())));
  b.Set(made, "message", b.String(status.message()));
  return made;
}

Json EstimateJson(Builder& b, const TargetEstimate& estimate) {
  const ErrorAssessment& assessment = estimate.assessment;
  Json made = b.Object();
  b.Set(made, "reason", b.Name(NameIn(kUnavailableNames, assessment.reason())));
  b.Set(made, "estimate", b.OptionalNumber(assessment.estimate()));
  b.Set(made, "difference", b.OptionalNumber(assessment.difference()));
  return made;
}

// The weighted work of the accepted solves of an attempt.
double AttemptWeightedWork(const OdeAttempt& attempt,
                           const WorkWeights& weights) {
  double sum = 0.0;
  for (const std::optional<OdeWorkCounts>* work :
       {&attempt.coarse_work, &attempt.fine_work}) {
    if (work->has_value()) {
      sum += WeightedWork(**work, weights);
    }
  }
  return sum;
}

Json AttemptJson(Builder& b, const OdeAttempt& attempt,
                 const WorkWeights& weights) {
  Json estimates = b.Array();
  for (const TargetEstimate& estimate : attempt.estimates) {
    b.Append(estimates, EstimateJson(b, estimate));
  }
  Json made = b.Object();
  b.Set(made, "candidate", Json::Unsigned(attempt.candidate));
  b.Set(made, "card", b.String(attempt.card));
  b.Set(made, "coarse_steps", Json::Unsigned(attempt.coarse_steps));
  b.Set(made, "coarse_work",
        attempt.coarse_work.has_value() ? OdeWorkJson(b, *attempt.coarse_work)
                                        : Json::Null());
  b.Set(made, "fine_work",
        attempt.fine_work.has_value() ? OdeWorkJson(b, *attempt.fine_work)
                                      : Json::Null());
  b.Set(made, "weighted_work", b.Number(AttemptWeightedWork(attempt, weights)));
  b.Set(made, "time_work", TimeWorkJson(b, attempt.time_work));
  b.Set(made, "observe_work", ObserveWorkJson(b, attempt.observe_work));
  b.Set(made, "estimate_work", EstimateWorkJson(b, attempt.estimate_work));
  b.Set(made, "estimates", std::move(estimates));
  b.Set(made, "solve_status", StatusJson(b, attempt.solve_status));
  b.Set(made, "endpoint", b.OptionalNumber(attempt.endpoint));
  b.Set(made, "samples", Numbers(b, attempt.samples));
  b.Set(made, "time_ns", NanosecondsJson(attempt.time));
  return made;
}

std::string_view ReasonName(FailureReason reason) {
  return OrNone(FailureReasonName(reason), reason == FailureReason::kNone);
}

Json VerdictJson(Builder& b, const Verdict& verdict) {
  Json made = b.Object();
  b.Set(made, "outcome", b.Name(OutcomeName(verdict.outcome)));
  b.Set(made, "reason", b.Name(ReasonName(verdict.reason)));
  return made;
}

Json EventJson(Builder& b, const RunEvent& event) {
  Json made = b.Object();
  b.Set(made, "sequence", Json::Unsigned(event.sequence));
  b.Set(made, "kind", b.Name(RunEventKindName(event.kind)));
  b.Set(made, "attempt", Json::Unsigned(event.attempt));
  b.Set(made, "elapsed_ns", NanosecondsJson(event.elapsed));
  b.Set(made, "steps", Json::Unsigned(event.steps));
  b.Set(made, "state", b.Name(NameIn(kStateNames, event.state)));
  b.Set(made, "outcome", b.Name(OutcomeName(event.outcome)));
  b.Set(made, "reason", b.Name(ReasonName(event.reason)));
  return made;
}

Json EvidenceJson(Builder& b, const QoiEvidence& evidence) {
  Json made = b.Object();
  b.Set(made, "tolerance", b.Number(evidence.tolerance));
  b.Set(made, "evidence_class",
        b.Name(EvidenceClassName(evidence.evidence_class)));
  b.Set(made, "applicable", Json::Bool(evidence.applicable));
  b.Set(made, "estimate", b.OptionalNumber(evidence.estimate));
  return made;
}

Json QoiVerdictJson(Builder& b, const QoiVerdict& verdict) {
  Json made = b.Object();
  b.Set(made, "finding", b.Name(NameIn(kFindingNames, verdict.finding)));
  b.Set(made, "met",
        verdict.met.has_value() ? Json::Bool(*verdict.met) : Json::Null());
  return made;
}

Json ChargesJson(Builder& b, const RunCharges& charges) {
  Json phases = b.Object();
  for (const RunPhase phase : RunPhases()) {
    b.Set(phases, RunPhaseName(phase),
          NanosecondsJson(charges.phase_time[static_cast<std::size_t>(phase)]));
  }
  Json made = b.Object();
  b.Set(made, "phase_time_ns", std::move(phases));
  b.Set(made, "wall_time_ns", NanosecondsJson(charges.wall_time));
  b.Set(made, "time_work", TimeWorkJson(b, charges.time_work));
  b.Set(made, "observe_work", ObserveWorkJson(b, charges.observe_work));
  b.Set(made, "solve_work", OdeWorkJson(b, charges.solve_work));
  b.Set(made, "estimate_work", EstimateWorkJson(b, charges.estimate_work));
  b.Set(made, "weighted_work", b.Number(charges.weighted_work));
  b.Set(made, "peak_memory_bytes", Json::Unsigned(charges.peak_memory.bytes()));
  return made;
}

// The parts of `run` that hold lists.
void SetRunLists(Builder& b, Json& run, const OdeRunResult& result) {
  const WorkWeights weights =
      result.selection.has_value() ? result.selection->weights : WorkWeights{};
  Json attempts = b.Array();
  for (const OdeAttempt& attempt : result.attempts) {
    b.Append(attempts, AttemptJson(b, attempt, weights));
  }
  Json events = b.Array();
  for (const RunEvent& event : result.events) {
    b.Append(events, EventJson(b, event));
  }
  Json evidence = b.Array();
  for (const QoiEvidence& item : result.evidence) {
    b.Append(evidence, EvidenceJson(b, item));
  }
  Json verdicts = b.Array();
  for (const QoiVerdict& item : result.qoi_verdicts) {
    b.Append(verdicts, QoiVerdictJson(b, item));
  }
  b.Set(run, "attempts", std::move(attempts));
  b.Set(run, "events", std::move(events));
  b.Set(run, "evidence", std::move(evidence));
  b.Set(run, "qoi_verdicts", std::move(verdicts));
}

Json RunJson(Builder& b, const OdeRunResult& result) {
  Json run = b.Object();
  b.Set(run, "selection",
        result.selection.has_value() ? SelectionJson(b, *result.selection)
                                     : Json::Null());
  SetRunLists(b, run, result);
  b.Set(run, "retry", b.Name(NameIn(kRetryNames, result.retry)));
  b.Set(run, "retry_predicted_time_ns",
        result.retry_predicted_time.has_value()
            ? NanosecondsJson(*result.retry_predicted_time)
            : Json::Null());
  b.Set(run, "first_verdict",
        result.first_verdict.has_value() ? VerdictJson(b, *result.first_verdict)
                                         : Json::Null());
  b.Set(run, "state", b.Name(NameIn(kStateNames, result.state)));
  b.Set(run, "outcome", b.Name(OutcomeName(result.verdict.outcome)));
  b.Set(run, "reason", b.Name(ReasonName(result.verdict.reason)));
  b.Set(run, "charges", ChargesJson(b, result.charges));
  return run;
}

Status CheckRecord(const Json& record);

// ------------------------------------------------------ contract record

std::string QoiId(std::size_t target) { return "q" + std::to_string(target); }

std::string CandidateId(std::size_t index) {
  return "c" + std::to_string(index);
}

Json ProblemJson(Builder& b, std::string_view id,
                 const OdeRunRequest& request) {
  Json interval = b.Object();
  b.Set(interval, "start", b.Number(request.model.start));
  b.Set(interval, "end", b.Number(request.model.end));
  Json model = b.Object();
  b.Set(model, "name", b.String("relaxation"));
  b.Set(model, "epsilon", b.Number(request.model.epsilon));
  b.Set(model, "initial_value", b.Number(request.model.initial_value));
  b.Set(model, "interval", std::move(interval));
  Json qois = b.Array();
  for (std::size_t t = 0; t < request.targets.size(); ++t) {
    const SelectTarget& target = request.targets[t];
    const bool samples = target.qoi == SelectQoi::kSampledMax;
    Json qoi = b.Object();
    b.Set(qoi, "id", b.String(QoiId(t)));
    b.Set(qoi, "observation", b.String(samples ? "samples" : "endpoint"));
    b.Set(qoi, "metric", b.String("max_abs"));
    b.Set(qoi, "tolerance", b.Number(target.tolerance));
    if (samples) {
      b.Set(qoi, "times", Numbers(b, request.sample_times));
      b.Set(qoi, "interpolation", b.String("linear"));
    }
    b.Append(qois, std::move(qoi));
  }
  Json budget = b.Object();
  b.Set(budget, "wall_time_seconds",
        b.Number(request.budget.wall_time_seconds));
  b.Set(budget, "memory_bytes", Json::Unsigned(request.budget.memory_bytes));
  b.Set(budget, "devices", Strings(b, request.devices));
  Json made = b.Object();
  b.Set(made, "contract", b.String("problem_specification"));
  b.Set(made, "version", b.String(kNewestContractVersion));
  b.Set(made, "id", b.String(id));
  b.Set(made, "mode", b.Name(NameIn(kModeNames, request.mode)));
  b.Set(made, "model", std::move(model));
  b.Set(made, "qois", std::move(qois));
  b.Set(made, "budget", std::move(budget));
  return made;
}

// The six raw counts of the contract from the work of kernels.time (the
// scalar model has one unknown, so unknowns times steps are the steps).
Json ContractWorkJson(Builder& b, const TimeWork& work) {
  Json made = b.Object();
  b.Set(made, "rhs_evaluations", Json::Integer(work.rhs_evaluations));
  b.Set(made, "jacobian_evaluations", Json::Integer(work.jacobian_evaluations));
  b.Set(made, "nonlinear_solves", Json::Integer(work.algebra.nonlinear_solves));
  b.Set(made, "nonlinear_iterations",
        Json::Integer(work.algebra.newton_iterations));
  b.Set(made, "linear_solves", Json::Integer(work.algebra.linear_solves));
  b.Set(made, "unknowns_times_steps", Json::Integer(work.steps));
  return made;
}

Json ContractSelectionJson(Builder& b, const OdeSelection& selection) {
  Json weights = b.Object();
  b.Set(weights, "rhs_evaluations",
        b.Number(selection.weights.rhs_evaluations));
  b.Set(weights, "jacobian_evaluations",
        b.Number(selection.weights.jacobian_evaluations));
  b.Set(weights, "nonlinear_solves", b.Number(0.0));
  b.Set(weights, "nonlinear_iterations", b.Number(0.0));
  b.Set(weights, "linear_solves", b.Number(selection.weights.linear_solves));
  b.Set(weights, "unknowns_times_steps", b.Number(0.0));
  Json candidates = b.Array();
  for (std::size_t i = 0; i < selection.candidates.size(); ++i) {
    const OdeCandidate& candidate = selection.candidates[i];
    const bool admissible = candidate.exclusion == SelectExclusion::kNone;
    Json item = b.Object();
    b.Set(item, "id", b.String(CandidateId(i)));
    b.Set(item, "method", b.String(candidate.card));
    b.Set(item, "steps", Json::Unsigned(candidate.coarse_steps));
    b.Set(item, "device", b.String("cpu"));
    b.Set(item, "admissible", Json::Bool(admissible));
    if (!admissible) {
      b.Set(item, "reason", b.Name(SelectExclusionName(candidate.exclusion)));
    }
    b.Set(item, "predicted_work", b.Number(candidate.weighted_work));
    b.Append(candidates, std::move(item));
  }
  Json made = b.Object();
  b.Set(made, "work_weights", std::move(weights));
  b.Set(made, "weights_source", b.String(selection.weights_source));
  b.Set(made, "candidates", std::move(candidates));
  b.Set(made, "chosen",
        selection.chosen.has_value() ? b.String(CandidateId(*selection.chosen))
                                     : Json::Null());
  return made;
}

// Whether the request stopped inside its last attempt: cancelled or
// stopped by the budget at `attempt_started` or at `solved` with N steps,
// before the attempt was estimated. A stop at `retry_scheduled` follows a
// finished attempt.
bool StoppedInLastAttempt(const OdeRunResult& result) {
  const bool stopped = result.state == RunState::kCancelled ||
                       result.state == RunState::kStoppedByBudget;
  return stopped && !result.attempts.empty() &&
         result.attempts.back().solve_status.ok() &&
         result.attempts.back().estimates.empty();
}

std::string_view AttemptStatus(const OdeRunResult& result, std::size_t i) {
  const OdeAttempt& attempt = result.attempts[i];
  const bool last = i + 1 == result.attempts.size();
  if (last && StoppedInLastAttempt(result)) {
    return result.state == RunState::kCancelled ? "cancelled"
                                                : "stopped_by_budget";
  }
  if (!attempt.solve_status.ok() || !attempt.fine_work.has_value()) {
    return "failed";
  }
  return "completed";
}

Json ContractAttemptsJson(Builder& b, const OdeRunResult& result) {
  Json made = b.Array();
  for (std::size_t i = 0; i < result.attempts.size(); ++i) {
    const OdeAttempt& attempt = result.attempts[i];
    Json item = b.Object();
    b.Set(item, "candidate", b.String(CandidateId(attempt.candidate)));
    b.Set(item, "status", b.String(AttemptStatus(result, i)));
    b.Set(item, "accepted_steps", Json::Integer(attempt.time_work.steps));
    b.Set(item, "rejected_steps",
          Json::Integer(attempt.time_work.rejected_steps));
    b.Set(item, "work", ContractWorkJson(b, attempt.time_work));
    b.Append(made, std::move(item));
  }
  return made;
}

// The computed QoIs: those of the last attempt's delivered solution.
Json ContractResultsJson(Builder& b, const OdeRunRequest& request,
                         const OdeRunResult& result) {
  Json made = b.Array();
  if (result.attempts.empty() || !result.attempts.back().endpoint.has_value()) {
    return made;
  }
  const OdeAttempt& last = result.attempts.back();
  for (std::size_t t = 0; t < request.targets.size(); ++t) {
    const bool samples = request.targets[t].qoi == SelectQoi::kSampledMax;
    if (samples && last.samples.empty()) {
      continue;
    }
    Json item = b.Object();
    b.Set(item, "qoi", b.String(QoiId(t)));
    b.Set(item, "value",
          samples ? Numbers(b, last.samples) : b.Number(*last.endpoint));
    b.Append(made, std::move(item));
  }
  return made;
}

// The estimator of the assessment: that of the last attempt's candidate,
// else of the chosen or the first candidate.
std::string_view AssessedEstimator(const OdeRunResult& result,
                                   const OdeSelection& selection) {
  std::size_t index = 0;
  if (!result.attempts.empty()) {
    index = result.attempts.back().candidate;
  } else if (selection.chosen.has_value()) {
    index = *selection.chosen;
  }
  return index < selection.candidates.size()
             ? std::string_view(selection.candidates[index].estimator)
             : std::string_view();
}

Json ContractAssessmentJson(Builder& b, const OdeRunResult& result,
                            const OdeSelection& selection) {
  const std::string_view estimator = AssessedEstimator(result, selection);
  // RunOde() judges the estimates of the last attempt only when the request
  // completed and that attempt was estimated; otherwise the evidence is a
  // placeholder, no QoI was assessed and the contract lists none.
  const bool assessed =
      result.state == RunState::kCompleted && !result.attempts.empty() &&
      result.attempts.back().estimates.size() == result.evidence.size();
  Json qois = b.Array();
  for (std::size_t t = 0; assessed && t < result.evidence.size(); ++t) {
    const QoiEvidence& evidence = result.evidence[t];
    const std::optional<bool> met = t < result.qoi_verdicts.size()
                                        ? result.qoi_verdicts[t].met
                                        : std::nullopt;
    Json item = b.Object();
    b.Set(item, "qoi", b.String(QoiId(t)));
    b.Set(item, "tolerance", b.Number(evidence.tolerance));
    b.Set(item, "evidence_class",
          b.Name(EvidenceClassName(evidence.evidence_class)));
    b.Set(item, "estimator", b.Name(estimator));
    b.Set(item, "applicable", Json::Bool(evidence.applicable));
    b.Set(item, "estimate", b.OptionalNumber(evidence.estimate));
    b.Set(item, "met", met.has_value() ? Json::Bool(*met) : Json::Null());
    b.Append(qois, std::move(item));
  }
  Json made = b.Object();
  b.Set(made, "outcome", b.Name(OutcomeName(result.verdict.outcome)));
  if (result.verdict.outcome == Outcome::kFailed) {
    b.Set(made, "reason_code",
          b.Name(FailureReasonName(result.verdict.reason)));
  }
  b.Set(made, "qois", std::move(qois));
  return made;
}

// The contract phase of the interval that ends at `event`.
std::string_view ContractPhase(const OdeRunResult& result,
                               const RunEvent& event) {
  if (event.kind == RunEventKind::kAssessed) {
    return "assessment";
  }
  if (event.kind == RunEventKind::kSelected) {
    return "selection";
  }
  if (event.attempt > 0) {
    return "retries";
  }
  if (event.kind == RunEventKind::kEstimated) {
    return "estimation";
  }
  if (event.kind == RunEventKind::kSolved) {
    const bool coarse = !result.attempts.empty() &&
                        event.steps == result.attempts.front().coarse_steps;
    return coarse ? "estimation" : "trials";
  }
  return "initialisation";
}

// Seconds as RunOde() and Assess() compare them.
double Seconds(Nanoseconds time) {
  return static_cast<double>(time.count()) / 1e9;
}

Json ContractMeasuredJson(Builder& b, const OdeRunResult& result) {
  constexpr std::array<std::string_view, 6> kPhases = {
      "initialisation", "selection", "trials",
      "estimation",     "retries",   "assessment"};
  std::array<std::int64_t, kPhases.size()> ns{};
  for (std::size_t k = 1; k < result.events.size(); ++k) {
    const std::string_view phase = ContractPhase(result, result.events[k]);
    for (std::size_t p = 0; p < kPhases.size(); ++p) {
      if (kPhases[p] == phase) {
        ns[p] +=
            (result.events[k].elapsed - result.events[k - 1].elapsed).count();
      }
    }
  }
  Json phases = b.Object();
  for (std::size_t p = 0; p < kPhases.size(); ++p) {
    b.Set(phases, kPhases[p], b.Number(Seconds(Nanoseconds(ns[p]))));
  }
  Json made = b.Object();
  b.Set(made, "wall_time_seconds", b.Number(Seconds(result.charges.wall_time)));
  b.Set(made, "peak_memory_bytes",
        Json::Unsigned(result.charges.peak_memory.bytes()));
  b.Set(made, "phases", std::move(phases));
  return made;
}

Json ProvenanceJson(Builder& b, const RecordProvenance& provenance) {
  Json made = b.Object();
  b.Set(made, "engine_version", b.String(provenance.engine_version));
  b.Set(made, "commit", b.String(provenance.commit));
  return made;
}

Json ContractRunRecordJson(Builder& b, std::string_view id,
                           const RecordProvenance& provenance,
                           const OdeRunRequest& request,
                           const OdeRunResult& result,
                           const OdeSelection& selection) {
  Json cost = b.Object();
  b.Set(cost, "work", ContractWorkJson(b, result.charges.time_work));
  b.Set(cost, "weighted_work", b.Number(result.charges.weighted_work));
  b.Set(cost, "measured", ContractMeasuredJson(b, result));
  Json made = b.Object();
  b.Set(made, "contract", b.String("run_record"));
  b.Set(made, "version", b.String(kNewestContractVersion));
  b.Set(made, "id", b.String(id));
  b.Set(made, "problem", ProblemJson(b, id, request));
  b.Set(made, "provenance", ProvenanceJson(b, provenance));
  b.Set(made, "selection", ContractSelectionJson(b, selection));
  b.Set(made, "attempts", ContractAttemptsJson(b, result));
  b.Set(made, "results", ContractResultsJson(b, request, result));
  b.Set(made, "assessment", ContractAssessmentJson(b, result, selection));
  b.Set(made, "cost", std::move(cost));
  return made;
}

// ---------------------------------------------------------------- integers

// Whether a number is an integer written with a fraction or an exponent
// (`3.0`, `3e0`).
bool IntegralNotLiteral(const RecordValue& value) {
  if (value.kind() != RecordKind::kNumber) {
    return false;
  }
  const Result<std::string_view> text = value.AsNumberText();
  const Result<bool> integer = value.IsInteger();
  return text.ok() && integer.ok() && *integer &&
         text->find_first_of(".eE") != std::string_view::npos;
}

// What LiteralProbe() replaces: every number IntegralNotLiteral() (`only`
// npos) or only the `only`-th in document order; `seen` counts them and
// `pointers` receives the JSON pointer of each.
struct LiteralProbing {
  std::size_t only = static_cast<std::size_t>(-1);
  std::size_t seen = 0;
  std::vector<std::string>* pointers = nullptr;
};

// The JSON pointer token of a key (RFC 6901).
std::string PointerToken(std::string_view key) {
  std::string token;
  for (const char c : key) {
    if (c == '~') {
      token += "~0";
    } else if (c == '/') {
      token += "~1";
    } else {
      token.push_back(c);
    }
  }
  return token;
}

// A copy of `value`, at `pointer`, with the numbers LiteralProbing selects
// replaced by 0.5.
Result<RecordValue> LiteralProbe(const RecordValue& value,
                                 LiteralProbing& probing,
                                 const std::string& pointer) {
  if (IntegralNotLiteral(value)) {
    const std::size_t index = probing.seen++;
    if (probing.pointers != nullptr) {
      probing.pointers->push_back(pointer);
    }
    return probing.only == static_cast<std::size_t>(-1) || probing.only == index
               ? MakeRecordNumber("0.5")
               : CloneRecordValue(value);
  }
  const bool array = value.kind() == RecordKind::kArray;
  if (!array && value.kind() != RecordKind::kObject) {
    return CloneRecordValue(value);
  }
  Result<RecordValue> copy = array ? MakeRecordArray() : MakeRecordObject();
  if (!copy.ok()) {
    return copy;
  }
  for (std::size_t i = 0; i < value.size(); ++i) {
    const Result<const RecordValue*> element = value.At(i);
    if (!element.ok()) {
      return element.status();
    }
    std::string_view key;
    if (!array) {
      const Result<std::string_view> found = value.KeyAt(i);
      if (!found.ok()) {
        return found.status();
      }
      key = *found;
    }
    Result<RecordValue> probe = LiteralProbe(
        **element, probing,
        pointer + "/" + (array ? std::to_string(i) : PointerToken(key)));
    if (!probe.ok()) {
      return probe;
    }
    const Status added = array ? copy->Append(std::move(probe).value())
                               : copy->Set(key, std::move(probe).value());
    if (!added.ok()) {
      return added;
    }
  }
  return copy;
}

// The first place of a valid `value` where an integer of the schema is not
// written as an integer literal (lead decision 2026-12-22: such a number is
// refused, not read), as `<pointer>: integer literal`; empty if none.
// Every number written with a fraction or exponent whose value is an
// integer is replaced by 0.5 and the copy validated again with `validate`.
// Every place of the record schema and of contract run_record 0.1.0 that
// admits a number admits 0.5 (their only bounds on numbers are `minimum` 0
// and `exclusiveMinimum` 0, and no condition reads a number), so the copy
// is invalid where such a number stands for an integer. The place named is
// the first such number whose replacement alone makes the copy invalid.
template <typename Validate>
Result<std::string> IntegerNotLiteral(const RecordValue& value,
                                      Validate validate) {
  std::vector<std::string> pointers;
  LiteralProbing all;
  all.pointers = &pointers;
  Result<RecordValue> probe = LiteralProbe(value, all, std::string());
  if (!probe.ok()) {
    return probe.status();
  }
  if (pointers.empty()) {
    return std::string();
  }
  Result<std::vector<RecordViolation>> violations = validate(*probe);
  if (!violations.ok()) {
    return violations.status();
  }
  if (violations->empty()) {
    return std::string();
  }
  const std::string first = violations->front().pointer;
  for (std::size_t k = 0; k < pointers.size(); ++k) {
    LiteralProbing one;
    one.only = k;
    probe = LiteralProbe(value, one, std::string());
    if (!probe.ok()) {
      return probe.status();
    }
    violations = validate(*probe);
    if (!violations.ok()) {
      return violations.status();
    }
    if (!violations->empty()) {
      return pointers[k] + ": integer literal";
    }
  }
  return first + ": integer literal";
}

// The first violation of a contract document, as `<pointer>: <keyword>`;
// empty when it is valid.
Result<std::string> ContractViolation(const Json& document) {
  Result<RecordValue> value = RecordValueFromJson(document);
  if (!value.ok()) {
    return value.status();
  }
  std::vector<RecordViolation> violations;
  const Result<ContractDocument> valid =
      ValidateContractDocument(std::move(value).value(), &violations);
  if (valid.ok()) {
    if (valid->kind != ContractKind::kRunRecord) {
      return std::string("/contract: const");
    }
    const Result<const SchemaRegistry*> contracts = ContractSchemas();
    if (!contracts.ok()) {
      return contracts.status();
    }
    return IntegerNotLiteral(valid->value,
                             [&contracts](const RecordValue& probe) {
                               return (*contracts)->ValidateDocument(probe);
                             });
  }
  if (valid.status().code() == ErrorCode::kVersion || violations.empty()) {
    return valid.status();
  }
  return violations.front().pointer + ": " + violations.front().keyword;
}

// Sets `run_record` and `run_record_gap` of a record.
void SetContractRecord(Builder& b, Json& record, std::string_view id,
                       const RecordProvenance& provenance,
                       const OdeRunRequest& request,
                       const OdeRunResult* result) {
  const OdeSelection* selection =
      result != nullptr && result->selection.has_value() ? &*result->selection
                                                         : nullptr;
  std::string gap;
  if (result == nullptr) {
    gap = "run_record 0.1.0 requires a selection: the request was refused";
  } else if (selection == nullptr) {
    gap =
        "run_record 0.1.0 requires a selection: the request stopped "
        "before selection";
  } else if (selection->candidates.empty()) {
    gap = "run_record 0.1.0 requires a candidate: the selection has none";
  } else if (result->state == RunState::kCancelled &&
             !result->attempts.empty() && !StoppedInLastAttempt(*result)) {
    gap =
        "run_record 0.1.0 has failed/cancelled only with a cancelled "
        "attempt or none: the request was cancelled between attempts";
  }
  if (result != nullptr && selection != nullptr && gap.empty() && b.ok()) {
    Json document =
        ContractRunRecordJson(b, id, provenance, request, *result, *selection);
    if (!b.ok()) {
      return;
    }
    Result<std::string> violation = ContractViolation(document);
    if (!violation.ok()) {
      b.Fail(violation.status());
      return;
    }
    if (violation->empty()) {
      b.Set(record, "run_record", std::move(document));
      b.Set(record, "run_record_gap", Json::Null());
      return;
    }
    gap = "run_record 0.1.0 cannot represent the run: " + *violation;
  }
  b.Set(record, "run_record", Json::Null());
  b.Set(record, "run_record_gap", b.String(gap));
}

Result<Json> MakeRecord(std::string_view id, const RecordProvenance& provenance,
                        std::span<const MethodCard> cards,
                        const OdeRunRequest& request,
                        const OdeRunResult* result, const Status* refusal) {
  Builder b;
  Json ids = b.Array();
  for (const MethodCard& card : cards) {
    b.Append(ids, b.String(card.id));
  }
  Json record = b.Object();
  b.Set(record, "format", b.String(kFormat));
  b.Set(record, "version", b.String(kVersion));
  b.Set(record, "id", b.String(id));
  b.Set(record, "provenance", ProvenanceJson(b, provenance));
  b.Set(record, "cards", std::move(ids));
  b.Set(record, "request", RequestJson(b, request));
  b.Set(record, "refusal",
        refusal != nullptr ? StatusJson(b, *refusal) : Json::Null());
  b.Set(record, "run", result != nullptr ? RunJson(b, *result) : Json::Null());
  SetContractRecord(b, record, id, provenance, request, result);
  if (!b.ok()) {
    return b.TakeStatus();
  }
  if (Status status = CheckRecord(record); !status.ok()) {
    if (status.code() == ErrorCode::kAllocation) {
      return status;
    }
    return Status(ErrorCode::kInvalidArgument, status.message());
  }
  return record;
}

// --------------------------------------------------------------- reading

const Json* Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  return found.ok() ? *found : nullptr;
}

// Whether `object` is an object with exactly the members `keys`.
bool HasExactly(const Json& object,
                std::initializer_list<std::string_view> keys) {
  if (object.kind() != JsonKind::kObject || object.size() != keys.size()) {
    return false;
  }
  return std::ranges::all_of(keys, [&object](std::string_view key) {
    return Member(object, key) != nullptr;
  });
}

bool IsKind(const Json* value, JsonKind kind) {
  return value != nullptr && value->kind() == kind;
}

std::optional<std::string_view> StringOf(const Json* value) {
  if (!IsKind(value, JsonKind::kString)) {
    return std::nullopt;
  }
  const Result<std::string_view> text = value->AsString();
  return text.ok() ? std::optional<std::string_view>(*text) : std::nullopt;
}

// A number; an integer (a JSON number written without fraction or
// exponent, as the schema admits for `number`) is converted.
std::optional<double> NumberOf(const Json* value) {
  if (IsKind(value, JsonKind::kInteger)) {
    const Result<std::int64_t> integer = value->AsInt64();
    if (integer.ok()) {
      return static_cast<double>(*integer);
    }
    const Result<std::uint64_t> large = value->AsUint64();
    return large.ok() ? std::optional<double>(static_cast<double>(*large))
                      : std::nullopt;
  }
  if (!IsKind(value, JsonKind::kNumber)) {
    return std::nullopt;
  }
  const Result<double> number = value->AsNumber();
  return number.ok() ? std::optional<double>(*number) : std::nullopt;
}

// An integer of the schema: ReadRunRecord() and CheckRecord() refuse one
// not written as an integer literal (CheckIntegerLiterals()), so only an
// integer of the Json is read.
std::optional<std::uint64_t> UnsignedOf(const Json* value) {
  if (!IsKind(value, JsonKind::kInteger)) {
    return std::nullopt;
  }
  const Result<std::uint64_t> number = value->AsUint64();
  return number.ok() ? std::optional<std::uint64_t>(*number) : std::nullopt;
}

std::optional<std::int64_t> IntegerOf(const Json* value) {
  if (!IsKind(value, JsonKind::kInteger)) {
    return std::nullopt;
  }
  const Result<std::int64_t> number = value->AsInt64();
  return number.ok() ? std::optional<std::int64_t>(*number) : std::nullopt;
}

const Json* ElementOf(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  return found.ok() ? *found : nullptr;
}

// The request of a record, owning what OdeRunRequest views.
struct StoredRequest {
  RequestMode mode = RequestMode::kNormal;
  RelaxationModel model;
  std::vector<std::string> device_names;
  std::vector<std::string_view> devices;
  std::vector<SelectTarget> targets;
  std::vector<double> sample_times;
  AssessBudget budget;

  [[nodiscard]] OdeRunRequest View() const {
    OdeRunRequest request;
    request.mode = mode;
    request.model = model;
    request.devices = devices;
    request.targets = targets;
    request.sample_times = sample_times;
    request.budget = budget;
    return request;
  }
};

Status ReadModel(const Json* model, RelaxationModel& out) {
  if (model == nullptr ||
      !HasExactly(*model, {"epsilon", "initial_value", "start", "end"})) {
    return Malformed("engine.record: request.model is malformed");
  }
  const std::optional<double> epsilon = NumberOf(Member(*model, "epsilon"));
  const std::optional<double> initial =
      NumberOf(Member(*model, "initial_value"));
  const std::optional<double> start = NumberOf(Member(*model, "start"));
  const std::optional<double> end = NumberOf(Member(*model, "end"));
  if (!epsilon.has_value() || !initial.has_value() || !start.has_value() ||
      !end.has_value()) {
    return Malformed("engine.record: request.model is malformed");
  }
  out.epsilon = *epsilon;
  out.initial_value = *initial;
  out.start = *start;
  out.end = *end;
  return Status::Ok();
}

Status ReadTargets(const Json* targets, std::vector<SelectTarget>& out) {
  if (!IsKind(targets, JsonKind::kArray)) {
    return Malformed("engine.record: request.targets is malformed");
  }
  for (std::size_t i = 0; i < targets->size(); ++i) {
    const Json* item = ElementOf(*targets, i);
    if (item == nullptr || !HasExactly(*item, {"qoi", "tolerance"})) {
      return Malformed("engine.record: request.targets is malformed");
    }
    const std::optional<std::string_view> qoi_name =
        StringOf(Member(*item, "qoi"));
    const std::optional<SelectQoi> qoi =
        qoi_name.has_value() ? ValueIn<SelectQoi>(kQoiNames, *qoi_name)
                             : std::nullopt;
    const std::optional<double> tolerance =
        NumberOf(Member(*item, "tolerance"));
    if (!qoi.has_value() || !tolerance.has_value()) {
      return Malformed("engine.record: request.targets is malformed");
    }
    out.push_back({*qoi, *tolerance});
  }
  return Status::Ok();
}

Status ReadLists(const Json& request, StoredRequest& out) {
  const Json* devices = Member(request, "devices");
  const Json* times = Member(request, "sample_times");
  if (!IsKind(devices, JsonKind::kArray) || !IsKind(times, JsonKind::kArray)) {
    return Malformed("engine.record: request lists are malformed");
  }
  for (std::size_t i = 0; i < devices->size(); ++i) {
    const std::optional<std::string_view> name =
        StringOf(ElementOf(*devices, i));
    if (!name.has_value()) {
      return Malformed("engine.record: request.devices is malformed");
    }
    out.device_names.emplace_back(*name);
  }
  out.devices.assign(out.device_names.begin(), out.device_names.end());
  for (std::size_t i = 0; i < times->size(); ++i) {
    const std::optional<double> time = NumberOf(ElementOf(*times, i));
    if (!time.has_value()) {
      return Malformed("engine.record: request.sample_times is malformed");
    }
    out.sample_times.push_back(*time);
  }
  return ReadTargets(Member(request, "targets"), out.targets);
}

Status ReadBudget(const Json* budget, AssessBudget& out) {
  if (budget == nullptr ||
      !HasExactly(*budget, {"wall_time_seconds", "memory_bytes"})) {
    return Malformed("engine.record: request.budget is malformed");
  }
  const std::optional<double> wall =
      NumberOf(Member(*budget, "wall_time_seconds"));
  const std::optional<std::uint64_t> memory =
      UnsignedOf(Member(*budget, "memory_bytes"));
  if (!wall.has_value() || !memory.has_value()) {
    return Malformed("engine.record: request.budget is malformed");
  }
  out.wall_time_seconds = *wall;
  out.memory_bytes = *memory;
  return Status::Ok();
}

Result<StoredRequest> ReadRequest(const Json* request) {
  if (request == nullptr ||
      !HasExactly(*request, {"mode", "model", "devices", "targets",
                             "sample_times", "budget"})) {
    return Malformed("engine.record: request is malformed");
  }
  StoredRequest out;
  const std::optional<std::string_view> mode_name =
      StringOf(Member(*request, "mode"));
  const std::optional<RequestMode> mode =
      mode_name.has_value() ? ValueIn<RequestMode>(kModeNames, *mode_name)
                            : std::nullopt;
  if (!mode.has_value()) {
    return Malformed("engine.record: request.mode is malformed");
  }
  out.mode = *mode;
  try {
    if (Status status = ReadModel(Member(*request, "model"), out.model);
        !status.ok()) {
      return status;
    }
    if (Status status = ReadLists(*request, out); !status.ok()) {
      return status;
    }
    if (Status status = ReadBudget(Member(*request, "budget"), out.budget);
        !status.ok()) {
      return status;
    }
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  return out;
}

// The registry of the record's schema, made once.
const Result<SchemaRegistry>& RecordSchemas() {
  static const Result<SchemaRegistry> registry =
      []() -> Result<SchemaRegistry> {
    Result<RecordValue> schema = ReadRecordText(kRecordSchema);
    if (!schema.ok()) {
      return schema.status();
    }
    std::vector<RecordValue> schemas;
    try {
      schemas.push_back(std::move(schema).value());
    } catch (const std::bad_alloc&) {
      return OutOfMemory();
    }
    return MakeSchemaRegistry(std::move(schemas));
  }();
  return registry;
}

// Validates a record against the schema.
Status CheckSchema(const Json& record) {
  const Result<SchemaRegistry>& registry = RecordSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  Result<RecordValue> value = RecordValueFromJson(record);
  if (!value.ok()) {
    return value.status();
  }
  const Result<std::vector<RecordViolation>> violations =
      registry->Validate(*value, kRecordSchemaId);
  if (!violations.ok()) {
    return violations.status();
  }
  if (!violations->empty()) {
    return Malformed("engine.record: " + violations->front().pointer + ": " +
                     violations->front().keyword);
  }
  const Result<std::string> literal =
      IntegerNotLiteral(*value, [&registry](const RecordValue& probe) {
        return registry->Validate(probe, kRecordSchemaId);
      });
  if (!literal.ok()) {
    return literal.status();
  }
  if (!literal->empty()) {
    return Malformed("engine.record: " + *literal);
  }
  return Status::Ok();
}

// The per-target arrays of a run have the length of the targets: the
// evidence and the judgements always; the estimates of an attempt when an
// `estimated` event names the attempt, else none; each candidate's
// predictions all targets or none.
Status CheckTargets(const Json& record) {
  const std::size_t targets =
      Member(*Member(record, "request"), "targets")->size();
  const Json& run = *Member(record, "run");
  bool aligned = Member(run, "evidence")->size() == targets &&
                 Member(run, "qoi_verdicts")->size() == targets;
  const Json& events = *Member(run, "events");
  const Json& attempts = *Member(run, "attempts");
  for (std::size_t i = 0; aligned && i < attempts.size(); ++i) {
    bool estimated = false;
    for (std::size_t e = 0; e < events.size(); ++e) {
      const Json* event = ElementOf(events, e);
      estimated =
          estimated || (event != nullptr &&
                        StringOf(Member(*event, "kind")) ==
                            std::optional<std::string_view>("estimated") &&
                        UnsignedOf(Member(*event, "attempt")) ==
                            std::optional<std::uint64_t>(i));
    }
    const Json* attempt = ElementOf(attempts, i);
    aligned = attempt != nullptr && Member(*attempt, "estimates")->size() ==
                                        (estimated ? targets : 0);
  }
  const Json& selection = *Member(run, "selection");
  const Json* candidates = selection.kind() == JsonKind::kObject
                               ? Member(selection, "candidates")
                               : nullptr;
  for (std::size_t i = 0;
       aligned && candidates != nullptr && i < candidates->size(); ++i) {
    const Json* candidate = ElementOf(*candidates, i);
    const std::size_t predictions =
        candidate != nullptr ? Member(*candidate, "predicted_estimates")->size()
                             : 0;
    aligned = predictions == 0 || predictions == targets;
  }
  return aligned ? Status::Ok()
                 : Malformed(
                       "engine.record: a per-target array has another "
                       "length than the targets");
}

// Every attempt's candidate is a candidate of the selection.
Status CheckCandidates(const Json& run) {
  const Json& attempts = *Member(run, "attempts");
  const Json& selection = *Member(run, "selection");
  const std::size_t candidates = selection.kind() == JsonKind::kObject
                                     ? Member(selection, "candidates")->size()
                                     : 0;
  for (std::size_t i = 0; i < attempts.size(); ++i) {
    const Json* attempt = ElementOf(attempts, i);
    const std::optional<std::uint64_t> index =
        attempt != nullptr ? UnsignedOf(Member(*attempt, "candidate"))
                           : std::nullopt;
    if (!index.has_value() || *index >= candidates) {
      return Malformed("engine.record: an attempt names no candidate");
    }
  }
  return Status::Ok();
}

// Validates the text of a record as written, before any number is rounded
// to a double (ADR 0005: `1.00000000000000001` is not an integer): the
// record schema and, when present, the run_record contract.
Status CheckText(std::string_view text) {
  Result<RecordValue> value = ReadRecordText(text);
  if (!value.ok()) {
    return value.status().code() == ErrorCode::kAllocation
               ? value.status()
               : Malformed("engine.record: the text is not a record");
  }
  const Result<SchemaRegistry>& registry = RecordSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  Result<std::vector<RecordViolation>> violations =
      registry->Validate(*value, kRecordSchemaId);
  if (!violations.ok()) {
    return violations.status();
  }
  const Result<const RecordValue*> contract = value->Find("run_record");
  if (violations->empty() && contract.ok() &&
      (*contract)->kind() == RecordKind::kObject) {
    const Result<const SchemaRegistry*> contracts = ContractSchemas();
    if (!contracts.ok()) {
      return contracts.status();
    }
    violations = (*contracts)->ValidateDocument(**contract);
    if (!violations.ok()) {
      return violations.status();
    }
  }
  if (!violations->empty()) {
    return Malformed("engine.record: " + violations->front().pointer + ": " +
                     violations->front().keyword);
  }
  return Status::Ok();
}

// The integer of the schemas the text writes, with every number exact, not
// as an integer literal (IntegerNotLiteral()), as `<pointer>: integer
// literal`; empty if there is none or the exact document is not valid, which
// CheckRecord() and CheckText() report. On the exact value the bounds of
// the schemas (`9223372036854775807.0`) are not rounded past.
Result<std::string> TextIntegerNotLiteral(std::string_view text) {
  Result<RecordValue> value = ReadRecordText(text);
  if (!value.ok()) {
    return value.status().code() == ErrorCode::kAllocation
               ? Result<std::string>(value.status())
               : Result<std::string>(std::string());
  }
  const Result<SchemaRegistry>& registry = RecordSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  auto record = [&registry](const RecordValue& probe) {
    return registry->Validate(probe, kRecordSchemaId);
  };
  const Result<std::vector<RecordViolation>> violations = record(*value);
  if (!violations.ok()) {
    return violations.status();
  }
  if (!violations->empty()) {
    return std::string();
  }
  Result<std::string> literal = IntegerNotLiteral(*value, record);
  if (!literal.ok() || !literal->empty()) {
    return literal;
  }
  const Result<const RecordValue*> contract = value->Find("run_record");
  if (!contract.ok() || (*contract)->kind() != RecordKind::kObject) {
    return std::string();
  }
  const Result<const SchemaRegistry*> contracts = ContractSchemas();
  if (!contracts.ok()) {
    return contracts.status();
  }
  auto document = [&contracts](const RecordValue& probe) {
    return (*contracts)->ValidateDocument(probe);
  };
  const Result<std::vector<RecordViolation>> broken = document(**contract);
  if (!broken.ok()) {
    return broken.status();
  }
  if (!broken->empty()) {
    return std::string();
  }
  literal = IntegerNotLiteral(**contract, document);
  if (!literal.ok() || literal->empty()) {
    return literal;
  }
  return "run_record" + *literal;
}

Status CheckRecord(const Json& record) {
  if (record.kind() != JsonKind::kObject ||
      StringOf(Member(record, "format")) != std::optional(kFormat)) {
    return Malformed("engine.record: not a record");
  }
  const std::optional<std::string_view> version =
      StringOf(Member(record, "version"));
  if (version.has_value() && *version != kVersion) {
    return Status(ErrorCode::kVersion,
                  "engine.record: the record has another version");
  }
  if (Status status = CheckSchema(record); !status.ok()) {
    return status;
  }
  const bool refused = Member(record, "refusal")->kind() != JsonKind::kNull;
  const Json& run = *Member(record, "run");
  if (refused == (run.kind() != JsonKind::kNull)) {
    return Malformed("engine.record: exactly one of refusal and run is null");
  }
  const Json& contract = *Member(record, "run_record");
  const bool has_contract = contract.kind() != JsonKind::kNull;
  if (has_contract ==
      (Member(record, "run_record_gap")->kind() != JsonKind::kNull)) {
    return Malformed(
        "engine.record: exactly one of run_record and run_record_gap is null");
  }
  if (has_contract) {
    const Result<std::string> violation = ContractViolation(contract);
    if (!violation.ok()) {
      return violation.status();
    }
    if (!violation->empty()) {
      return Malformed("engine.record: run_record" + *violation);
    }
  }
  if (refused) {
    return Status::Ok();
  }
  if (Status status = CheckTargets(record); !status.ok()) {
    return status;
  }
  return CheckCandidates(run);
}

// ---------------------------------------------------------------- replay

// Returns, at its k-th reading, the k-th recorded elapsed time; after the
// last one, the last one again (the replay then has more events, which the
// comparison reports).
class ReplayClock final : public Clock {
 public:
  explicit ReplayClock(std::vector<Nanoseconds> readings)
      : readings_(std::move(readings)) {}
  ReplayClock(const ReplayClock&) = delete;
  ReplayClock& operator=(const ReplayClock&) = delete;
  ReplayClock(ReplayClock&&) = delete;
  ReplayClock& operator=(ReplayClock&&) = delete;
  ~ReplayClock() override = default;

  [[nodiscard]] Nanoseconds Now() const noexcept override {
    if (readings_.empty()) {
      return Nanoseconds(0);
    }
    const std::size_t at =
        next_ < readings_.size() ? next_ : readings_.size() - 1;
    ++next_;
    return readings_[at];
  }

 private:
  std::vector<Nanoseconds> readings_;
  mutable std::size_t next_ = 0;
};

// Requests the cancellation when it receives the event `cancel_at`.
struct CancelAt {
  RunCancellation* cancellation = nullptr;
  std::optional<std::uint64_t> cancel_at;

  static void Notify(void* data, const RunEvent& event) noexcept {
    auto* self = static_cast<CancelAt*>(data);
    if (self->cancel_at == std::optional(event.sequence)) {
      self->cancellation->Request();
    }
  }
};

struct ReplayPlan {
  std::vector<Nanoseconds> readings;
  std::optional<std::uint64_t> cancel_at;
};

Result<ReplayPlan> PlanOf(const Json& run) {
  ReplayPlan plan;
  if (run.kind() == JsonKind::kNull) {
    return plan;
  }
  const Json& events = *Member(run, "events");
  try {
    for (std::size_t k = 0; k < events.size(); ++k) {
      const Json* event = ElementOf(events, k);
      const std::optional<std::int64_t> elapsed =
          event != nullptr ? IntegerOf(Member(*event, "elapsed_ns"))
                           : std::nullopt;
      if (!elapsed.has_value()) {
        return Malformed("engine.record: an event has no elapsed_ns");
      }
      plan.readings.emplace_back(*elapsed);
      if (k > 0 &&
          StringOf(Member(*event, "kind")) ==
              std::optional(RunEventKindName(RunEventKind::kStopped)) &&
          StringOf(Member(*event, "state")) ==
              std::optional(NameIn(kStateNames, RunState::kCancelled))) {
        plan.cancel_at = k - 1;
      }
    }
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  return plan;
}

bool SameCards(std::span<const MethodCard> cards, const Json& ids) {
  if (cards.size() != ids.size()) {
    return false;
  }
  for (std::size_t i = 0; i < cards.size(); ++i) {
    if (StringOf(ElementOf(ids, i)) !=
        std::optional<std::string_view>(cards[i].id)) {
      return false;
    }
  }
  return true;
}

// A copy of `object` without the member `skip`.
Result<Json> Without(const Json& object, std::string_view skip) {
  Result<Json> made = MakeJsonObject();
  if (!made.ok()) {
    return made;
  }
  for (std::size_t i = 0; i < object.size(); ++i) {
    const Result<std::string_view> key = object.KeyAt(i);
    const Result<const Json*> value = object.At(i);
    if (!key.ok() || !value.ok()) {
      return Status(ErrorCode::kInternal, "engine.record: bad member");
    }
    if (*key == skip) {
      continue;
    }
    Result<Json> copy = CloneJson(**value);
    if (!copy.ok()) {
      return copy.status();
    }
    if (Status status = made->Set(*key, std::move(copy).value());
        !status.ok()) {
      return status;
    }
  }
  return made;
}

// A copy of `object` without the member `skip` of the object at `path`
// below it (`object` itself for an empty path); a missing member or one
// that is not an object is copied as it is.
Result<Json> WithoutAt(const Json& object,
                       std::span<const std::string_view> path,
                       std::string_view skip) {
  if (object.kind() != JsonKind::kObject) {
    return CloneJson(object);
  }
  if (path.empty()) {
    return Without(object, skip);
  }
  Result<Json> made = MakeJsonObject();
  if (!made.ok()) {
    return made;
  }
  for (std::size_t i = 0; i < object.size(); ++i) {
    const Result<std::string_view> key = object.KeyAt(i);
    const Result<const Json*> value = object.At(i);
    if (!key.ok() || !value.ok()) {
      return Status(ErrorCode::kInternal, "engine.record: bad member");
    }
    Result<Json> copy = *key == path.front()
                            ? WithoutAt(**value, path.subspan(1), skip)
                            : CloneJson(**value);
    if (!copy.ok()) {
      return copy.status();
    }
    if (Status status = made->Set(*key, std::move(copy).value());
        !status.ok()) {
      return status;
    }
  }
  return made;
}

// Whether the run records of two records are the same, but for the peak
// memory.
Result<bool> SameContract(const Json& stored, const Json& replayed) {
  constexpr std::array<std::string_view, 2> kMeasured = {"cost", "measured"};
  Result<Json> left =
      WithoutAt(*Member(stored, "run_record"), kMeasured, "peak_memory_bytes");
  Result<Json> right = WithoutAt(*Member(replayed, "run_record"), kMeasured,
                                 "peak_memory_bytes");
  if (!left.ok()) {
    return left.status();
  }
  if (!right.ok()) {
    return right.status();
  }
  return left->Equals(*right);
}

enum class Group : std::uint8_t {
  kStrategy,
  kSteps,
  kVerdict,
  kCost,
  kContract
};

// The group of a member of `run`.
Group GroupOf(std::string_view key) {
  if (key == "selection" || key == "retry" ||
      key == "retry_predicted_time_ns") {
    return Group::kStrategy;
  }
  if (key == "events" || key == "attempts") {
    return Group::kSteps;
  }
  if (key == "charges") {
    return Group::kCost;
  }
  return Group::kVerdict;
}

// The strategy of each attempt: its candidate, card and N.
Result<Json> AttemptStrategies(const Json& attempts) {
  Builder b;
  Json made = b.Array();
  for (std::size_t i = 0; i < attempts.size(); ++i) {
    const Json* attempt = ElementOf(attempts, i);
    Json item = b.Object();
    for (const std::string_view key : {"candidate", "card", "coarse_steps"}) {
      const Json* value = attempt != nullptr ? Member(*attempt, key) : nullptr;
      if (value == nullptr) {
        b.Set(item, key, Json::Null());
        continue;
      }
      Result<Json> copy = CloneJson(*value);
      if (!copy.ok()) {
        return copy.status();
      }
      b.Set(item, key, std::move(copy).value());
    }
    b.Append(made, std::move(item));
  }
  if (!b.ok()) {
    return b.TakeStatus();
  }
  return made;
}

// Whether member `key` of the two runs is the same (the charges without
// peak memory).
Result<bool> SameMember(const Json& stored, const Json& replayed,
                        std::string_view key) {
  const Json* a = Member(stored, key);
  const Json* b = Member(replayed, key);
  if (a == nullptr || b == nullptr) {
    return a == b;
  }
  if (key != "charges" || a->kind() != JsonKind::kObject ||
      b->kind() != JsonKind::kObject) {
    return a->Equals(*b);
  }
  Result<Json> left = Without(*a, "peak_memory_bytes");
  Result<Json> right = Without(*b, "peak_memory_bytes");
  if (!left.ok()) {
    return left.status();
  }
  if (!right.ok()) {
    return right.status();
  }
  return left->Equals(*right);
}

// Records a difference of `key` in `group`.
Status Differ(ReplayReport& report, Group group, std::string_view key) {
  switch (group) {
    case Group::kStrategy:
      report.strategy_identical = false;
      break;
    case Group::kSteps:
      report.steps_identical = false;
      break;
    case Group::kVerdict:
      report.verdict_identical = false;
      break;
    case Group::kCost:
      report.cost_identical = false;
      break;
    case Group::kContract:
      report.contract_identical = false;
      break;
  }
  try {
    report.differences.emplace_back(key);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  return Status::Ok();
}

// Compares two runs that are both objects, member by member.
Status CompareRuns(const Json& stored, const Json& replayed,
                   ReplayReport& report) {
  for (const Json* run : {&stored, &replayed}) {
    for (std::size_t i = 0; i < run->size(); ++i) {
      const Result<std::string_view> key = run->KeyAt(i);
      if (!key.ok()) {
        return key.status();
      }
      // A key of `replayed` that `stored` also has was compared already.
      if (run == &replayed && Member(stored, *key) != nullptr) {
        continue;
      }
      const Result<bool> same = SameMember(stored, replayed, *key);
      if (!same.ok()) {
        return same.status();
      }
      if (!*same) {
        if (Status status = Differ(report, GroupOf(*key), *key); !status.ok()) {
          return status;
        }
      }
    }
  }
  // The strategy part of the attempts: a difference in their work alone is
  // a difference of steps, not of strategy.
  Result<Json> left = AttemptStrategies(*Member(stored, "attempts"));
  Result<Json> right = AttemptStrategies(*Member(replayed, "attempts"));
  if (!left.ok()) {
    return left.status();
  }
  if (!right.ok()) {
    return right.status();
  }
  if (!left->Equals(*right)) {
    report.strategy_identical = false;
  }
  return Status::Ok();
}

Status Compare(const Json& stored, const Json& replayed, ReplayReport& report) {
  report.strategy_identical = true;
  report.steps_identical = true;
  report.verdict_identical = true;
  report.cost_identical = true;
  report.contract_identical = true;
  const Result<bool> same_contract = SameContract(stored, replayed);
  if (!same_contract.ok()) {
    return same_contract.status();
  }
  if (!*same_contract) {
    if (Status status = Differ(report, Group::kContract, "run_record");
        !status.ok()) {
      return status;
    }
  }
  if (!Member(stored, "run_record_gap")
           ->Equals(*Member(replayed, "run_record_gap"))) {
    if (Status status = Differ(report, Group::kContract, "run_record_gap");
        !status.ok()) {
      return status;
    }
  }
  const Json& stored_refusal = *Member(stored, "refusal");
  const Json& replayed_refusal = *Member(replayed, "refusal");
  if (!stored_refusal.Equals(replayed_refusal)) {
    if (Status status = Differ(report, Group::kVerdict, "refusal");
        !status.ok()) {
      return status;
    }
  }
  const Json& stored_run = *Member(stored, "run");
  const Json& replayed_run = *Member(replayed, "run");
  if (stored_run.kind() == JsonKind::kObject &&
      replayed_run.kind() == JsonKind::kObject) {
    return CompareRuns(stored_run, replayed_run, report);
  }
  if (!stored_run.Equals(replayed_run)) {
    // One ran and the other was refused: every group differs.
    report.strategy_identical = false;
    report.steps_identical = false;
    report.cost_identical = false;
    return Differ(report, Group::kVerdict, "run");
  }
  return Status::Ok();
}

// ------------------------------------------------------------ CSV export

// Appends a CSV field, quoted when it holds a comma, a quotation mark or a
// line end (RFC 4180).
void AppendField(std::string& line, std::string_view field) {
  if (field.find_first_of(",\"\r\n") == std::string_view::npos) {
    line.append(field);
    return;
  }
  line.push_back('"');
  for (const char c : field) {
    if (c == '"') {
      line.push_back('"');
    }
    line.push_back(c);
  }
  line.push_back('"');
}

std::string NumberText(double value) {
  std::array<char, 64> buffer{};
  const std::to_chars_result made =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  return made.ec == std::errc() ? std::string(buffer.data(), made.ptr)
                                : std::string();
}

// The text of a scalar member: a number in shortest form, an integer in
// decimal, a string as is, a boolean as true or false; empty for null or
// a missing member.
std::string ScalarText(const Json* value) {
  if (value == nullptr) {
    return {};
  }
  switch (value->kind()) {
    case JsonKind::kNumber: {
      const std::optional<double> number = NumberOf(value);
      return number.has_value() ? NumberText(*number) : std::string();
    }
    case JsonKind::kInteger: {
      const std::optional<std::int64_t> signed_value = IntegerOf(value);
      if (signed_value.has_value()) {
        return std::to_string(*signed_value);
      }
      const std::optional<std::uint64_t> unsigned_value = UnsignedOf(value);
      return unsigned_value.has_value() ? std::to_string(*unsigned_value)
                                        : std::string();
    }
    case JsonKind::kString: {
      const std::optional<std::string_view> text = StringOf(value);
      return text.has_value() ? std::string(*text) : std::string();
    }
    case JsonKind::kBool: {
      const Result<bool> flag = value->AsBool();
      return flag.ok() && *flag ? "true" : "false";
    }
    default:
      return {};
  }
}

constexpr std::array<std::string_view, 20> kColumns = {
    "rows_version",
    "record_version",
    "record",
    "attempt",
    "card",
    "coarse_steps",
    "target",
    "qoi",
    "tolerance",
    "predicted_estimate",
    "estimate",
    "met",
    "predicted_weighted_work",
    "weighted_work",
    "attempt_time_ns",
    "wall_time_ns",
    "state",
    "outcome",
    "reason",
    "refusal"};

using Row = std::array<std::string, kColumns.size()>;

// The index of each column in kColumns.
constexpr std::size_t kColumnRowsVersion = 0;
constexpr std::size_t kColumnRecordVersion = 1;
constexpr std::size_t kColumnRecordId = 2;
constexpr std::size_t kColumnAttempt = 3;
constexpr std::size_t kColumnCard = 4;
constexpr std::size_t kColumnCoarseSteps = 5;
constexpr std::size_t kColumnTarget = 6;
constexpr std::size_t kColumnQoi = 7;
constexpr std::size_t kColumnTolerance = 8;
constexpr std::size_t kColumnPredictedEstimate = 9;
constexpr std::size_t kColumnEstimate = 10;
constexpr std::size_t kColumnMet = 11;
constexpr std::size_t kColumnPredictedWeightedWork = 12;
constexpr std::size_t kColumnWeightedWork = 13;
constexpr std::size_t kColumnAttemptTime = 14;
constexpr std::size_t kColumnWallTime = 15;
constexpr std::size_t kColumnState = 16;
constexpr std::size_t kColumnOutcome = 17;
constexpr std::size_t kColumnReason = 18;
constexpr std::size_t kColumnRefusal = 19;

void AppendRow(std::string& text, const Row& row) {
  for (std::size_t i = 0; i < row.size(); ++i) {
    if (i > 0) {
      text.push_back(',');
    }
    AppendField(text, row[i]);
  }
  text.push_back('\n');
}

const Json* Path(const Json* value,
                 std::initializer_list<std::string_view> keys) {
  for (const std::string_view key : keys) {
    if (value == nullptr || value->kind() != JsonKind::kObject) {
      return nullptr;
    }
    value = Member(*value, key);
  }
  return value;
}

const Json* At(const Json* array, std::optional<std::uint64_t> index) {
  if (!IsKind(array, JsonKind::kArray) || !index.has_value()) {
    return nullptr;
  }
  return ElementOf(*array, static_cast<std::size_t>(*index));
}

// The columns of a record shared by all its rows.
Row RecordRow(const Json& record) {
  Row row;
  row[kColumnRowsVersion] = std::string(kRowsVersion);
  row[kColumnRecordVersion] = ScalarText(Member(record, "version"));
  row[kColumnRecordId] = ScalarText(Member(record, "id"));
  const Json& run = *Member(record, "run");
  if (run.kind() == JsonKind::kNull) {
    row[kColumnRefusal] = ScalarText(Path(Member(record, "refusal"), {"code"}));
    row[kColumnState] = "invalid_request";
    row[kColumnOutcome] = std::string(OutcomeName(Outcome::kFailed));
    row[kColumnReason] = "invalid_request";
    return row;
  }
  row[kColumnWallTime] = ScalarText(Path(&run, {"charges", "wall_time_ns"}));
  row[kColumnState] = ScalarText(Member(run, "state"));
  row[kColumnOutcome] = ScalarText(Member(run, "outcome"));
  row[kColumnReason] = ScalarText(Member(run, "reason"));
  return row;
}

// Fills the columns of attempt `a` (of `attempts` attempts) and target `t`.
Status FillAttempt(const Json& run, std::size_t a, std::size_t attempts,
                   std::size_t t, Row& row) {
  const Json* attempt = At(Member(run, "attempts"), a);
  if (attempt == nullptr) {
    return Malformed("engine.record: an attempt is malformed");
  }
  const std::optional<std::uint64_t> index =
      UnsignedOf(Member(*attempt, "candidate"));
  const Json* candidate = At(Path(&run, {"selection", "candidates"}), index);
  if (candidate == nullptr) {
    return Malformed("engine.record: an attempt has no candidate");
  }
  row[kColumnAttempt] = std::to_string(a);
  row[kColumnCard] = ScalarText(Member(*attempt, "card"));
  row[kColumnCoarseSteps] = ScalarText(Member(*attempt, "coarse_steps"));
  row[kColumnPredictedEstimate] =
      ScalarText(At(Member(*candidate, "predicted_estimates"), t));
  row[kColumnEstimate] =
      ScalarText(Path(At(Member(*attempt, "estimates"), t), {"estimate"}));
  if (a + 1 == attempts) {
    row[kColumnMet] =
        ScalarText(Path(At(Member(run, "qoi_verdicts"), t), {"met"}));
  }
  row[kColumnPredictedWeightedWork] =
      ScalarText(Member(*candidate, "weighted_work"));
  row[kColumnWeightedWork] = ScalarText(Member(*attempt, "weighted_work"));
  row[kColumnAttemptTime] = ScalarText(Member(*attempt, "time_ns"));
  return Status::Ok();
}

Status AppendRecordRows(const Json& record, std::string& text) {
  if (Status status = CheckRecord(record); !status.ok()) {
    return status;
  }
  const Json& targets = *Path(&record, {"request", "targets"});
  const Json& run = *Member(record, "run");
  const std::size_t attempts =
      run.kind() == JsonKind::kNull ? 0 : Member(run, "attempts")->size();
  const std::size_t target_rows = targets.size() > 0 ? targets.size() : 1;
  const Row base = RecordRow(record);
  for (std::size_t a = 0; a < (attempts > 0 ? attempts : 1); ++a) {
    for (std::size_t t = 0; t < target_rows; ++t) {
      Row row = base;
      if (t < targets.size()) {
        row[kColumnTarget] = std::to_string(t);
        row[kColumnQoi] = ScalarText(Path(At(&targets, t), {"qoi"}));
        row[kColumnTolerance] =
            ScalarText(Path(At(&targets, t), {"tolerance"}));
      }
      if (attempts > 0) {
        if (Status status = FillAttempt(run, a, attempts, t, row);
            !status.ok()) {
          return status;
        }
      }
      AppendRow(text, row);
    }
  }
  return Status::Ok();
}

}  // namespace

Result<ReplayReport> Replay(std::span<const MethodCard> cards,
                            const Json& record) {
  if (Status status = CheckRecord(record); !status.ok()) {
    return status;
  }
  if (!SameCards(cards, *Member(record, "cards"))) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.record: the cards differ from the record's");
  }
  Result<StoredRequest> stored = ReadRequest(Member(record, "request"));
  Result<ReplayPlan> plan = PlanOf(*Member(record, "run"));
  if (!stored.ok()) {
    return stored.status();
  }
  if (!plan.ok()) {
    return plan.status();
  }
  const ReplayClock clock(std::move(plan->readings));
  RunCancellation cancellation;
  CancelAt cancel{&cancellation, plan->cancel_at};
  RunControl control;
  control.clock = &clock;
  control.cancellation = &cancellation;
  control.sink = {&CancelAt::Notify, &cancel};
  const OdeRunRequest request = stored->View();
  Result<OdeRunResult> result = RunOde(cards, request, control);
  if (!result.ok() && result.status().code() != ErrorCode::kInvalidArgument) {
    return result.status();
  }
  // CheckRecord() found the id and the provenance strings.
  const std::string_view id =
      StringOf(Member(record, "id")).value_or(std::string_view());
  const Json* provenance_json = Member(record, "provenance");
  RecordProvenance provenance;
  provenance.engine_version = std::string(
      StringOf(Member(*provenance_json, "engine_version")).value_or(""));
  provenance.commit =
      std::string(StringOf(Member(*provenance_json, "commit")).value_or(""));
  Result<Json> replayed =
      result.ok()
          ? MakeRunRecord(id, provenance, cards, request, *result)
          : MakeRefusedRecord(id, provenance, cards, request, result.status());
  if (!replayed.ok()) {
    return replayed.status();
  }
  ReplayReport report;
  if (Status status = Compare(record, *replayed, report); !status.ok()) {
    return status;
  }
  report.replayed = std::move(replayed).value();
  if (result.ok()) {
    report.result = std::move(result).value();
  }
  return report;
}

Result<std::string> Export(std::span<const Json> records) {
  std::string text;
  try {
    Row header;
    for (std::size_t i = 0; i < kColumns.size(); ++i) {
      header[i] = std::string(kColumns[i]);
    }
    AppendRow(text, header);
    for (const Json& record : records) {
      if (Status status = AppendRecordRows(record, text); !status.ok()) {
        return status;
      }
    }
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  return text;
}

Result<Json> Make(std::string_view id, const RecordProvenance& provenance,
                  std::span<const MethodCard> cards,
                  const OdeRunRequest& request, const OdeRunResult* result,
                  const Status* refusal) {
  try {
    return MakeRecord(id, provenance, cards, request, result, refusal);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
}

Status Check(const Json& record) {
  try {
    return CheckRecord(record);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
}

Status CheckRead(const Json& record, std::string_view text) {
  try {
    // An integer not written as a literal is named first: read as a
    // double, a bound such as 9223372036854775807.0 rounds past the
    // schema's maximum.
    const Result<std::string> literal = TextIntegerNotLiteral(text);
    if (!literal.ok()) {
      return literal.status();
    }
    if (!literal->empty()) {
      return Malformed("engine.record: " + *literal);
    }
    if (Status status = CheckRecord(record); !status.ok()) {
      return status;
    }
    return CheckText(text);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
}

}  // namespace internal_engine_record

std::string_view RunRecordFormat() noexcept {
  return internal_engine_record::kFormat;
}

std::string_view RunRecordVersion() noexcept {
  return internal_engine_record::kVersion;
}

std::string_view CalibrationRowsVersion() noexcept {
  return internal_engine_record::kRowsVersion;
}

Result<Json> MakeRunRecord(std::string_view id,
                           const RecordProvenance& provenance,
                           std::span<const MethodCard> cards,
                           const OdeRunRequest& request,
                           const OdeRunResult& result) noexcept {
  return internal_engine_record::Make(id, provenance, cards, request, &result,
                                      nullptr);
}

Result<Json> MakeRefusedRecord(std::string_view id,
                               const RecordProvenance& provenance,
                               std::span<const MethodCard> cards,
                               const OdeRunRequest& request,
                               const Status& refusal) noexcept {
  if (refusal.code() != ErrorCode::kInvalidArgument) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.record: only a refusal of the request "
                  "(invalid-argument) is recorded");
  }
  return internal_engine_record::Make(id, provenance, cards, request, nullptr,
                                      &refusal);
}

Result<std::string> WriteRunRecord(const Json& record) noexcept {
  if (Status status = internal_engine_record::Check(record); !status.ok()) {
    return status;
  }
  return WriteJson(record);
}

Result<Json> ReadRunRecord(std::string_view text) noexcept {
  Result<Json> record = ParseJson(text);
  if (!record.ok()) {
    return record;
  }
  if (Status status = internal_engine_record::CheckRead(*record, text);
      !status.ok()) {
    return status;
  }
  return record;
}

Result<ReplayReport> ReplayRunRecord(std::span<const MethodCard> cards,
                                     const Json& record) noexcept {
  try {
    return internal_engine_record::Replay(cards, record);
  } catch (const std::bad_alloc&) {
    return internal_engine_record::OutOfMemory();
  }
}

Result<std::string> ExportCalibrationRows(
    std::span<const Json> records) noexcept {
  return internal_engine_record::Export(records);
}

}  // namespace imce
