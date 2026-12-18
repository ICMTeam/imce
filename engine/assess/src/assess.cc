// SPDX-License-Identifier: Apache-2.0
// engine.assess: the verdict of a request (see imce/engine/assess/assess.h).
#include "imce/engine/assess/assess.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "imce/foundation/core/status.h"

namespace imce {
namespace internal_engine_assess {
namespace {

constexpr std::array<Outcome, 6> kOutcomes = {Outcome::kTargetMet,
                                              Outcome::kTargetMissed,
                                              Outcome::kBudgetExceeded,
                                              Outcome::kInfeasible,
                                              Outcome::kAssessmentUnavailable,
                                              Outcome::kFailed};

Status Invalid(std::string_view message) {
  return Status(ErrorCode::kInvalidArgument, message);
}

bool ValidMode(RequestMode mode) {
  return mode == RequestMode::kNormal || mode == RequestMode::kBenchmark;
}

bool ValidState(RunState state) {
  switch (state) {
    case RunState::kCompleted:
    case RunState::kInfeasible:
    case RunState::kStoppedByBudget:
    case RunState::kCancelled:
    case RunState::kInvalidRequest:
    case RunState::kSolverFailure:
    case RunState::kInternalError:
      return true;
  }
  return false;
}

Status CheckQoi(const QoiEvidence& qoi, RequestMode mode) {
  if (!std::isfinite(qoi.tolerance) || qoi.tolerance <= 0.0) {
    return Invalid("assess: a tolerance is not finite and positive");
  }
  if (EvidenceClassName(qoi.evidence_class).empty()) {
    return Invalid("assess: an evidence class is outside the enumeration");
  }
  if (qoi.evidence_class == EvidenceClass::kReferenceError &&
      mode != RequestMode::kBenchmark) {
    return Invalid("assess: a reference error in normal mode (R9)");
  }
  if (!qoi.applicable) {
    if (qoi.estimate.has_value()) {
      return Invalid(
          "assess: an estimate where the estimator is not "
          "applicable (E1)");
    }
    return Status::Ok();
  }
  if (!qoi.estimate.has_value() || !std::isfinite(*qoi.estimate) ||
      *qoi.estimate < 0.0) {
    return Invalid(
        "assess: an applicable estimate is missing or not finite "
        "and non-negative");
  }
  return Status::Ok();
}

Status CheckInput(const AssessmentInput& input, std::size_t outputs) {
  if (outputs != input.qois.size()) {
    return Invalid("assess: the QoI verdicts and the QoIs differ in size");
  }
  if (!ValidMode(input.mode)) {
    return Invalid("assess: the mode is outside the enumeration");
  }
  if (!ValidState(input.state)) {
    return Invalid("assess: the run state is outside the enumeration");
  }
  if (input.state == RunState::kCompleted && input.qois.empty()) {
    return Invalid("assess: a completed run without a QoI");
  }
  if (!std::isfinite(input.budget.wall_time_seconds) ||
      input.budget.wall_time_seconds <= 0.0 || input.budget.memory_bytes == 0) {
    return Invalid("assess: the budget is not finite and positive");
  }
  if (!std::isfinite(input.measured.wall_time_seconds) ||
      input.measured.wall_time_seconds < 0.0) {
    return Invalid(
        "assess: the measured wall time is not finite and "
        "non-negative");
  }
  for (const QoiEvidence& qoi : input.qois) {
    Status status = CheckQoi(qoi, input.mode);
    if (!status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

// The judgement of one checked QoI of a completed run.
QoiVerdict Judge(const QoiEvidence& qoi) {
  if (qoi.evidence_class == EvidenceClass::kPrediction ||
      qoi.evidence_class == EvidenceClass::kIndicator) {
    return {QoiFinding::kCannotEstablish, std::nullopt};
  }
  // CheckQoi() admits an applicable QoI only with an estimate.
  if (!qoi.applicable || !qoi.estimate.has_value()) {
    return {QoiFinding::kNotApplicable, std::nullopt};
  }
  const bool met = *qoi.estimate <= qoi.tolerance;
  switch (qoi.evidence_class) {
    case EvidenceClass::kPosteriorEstimate:
      return {met ? QoiFinding::kMetByEstimate : QoiFinding::kEstimateExceeds,
              met};
    case EvidenceClass::kCertifiedBound:
      return {met ? QoiFinding::kMetByBound : QoiFinding::kBoundExceeds, met};
    default:  // kReferenceError, admitted by CheckQoi in benchmark mode only.
      return {met ? QoiFinding::kMetByReference : QoiFinding::kErrorExceeds,
              met};
  }
}

FailureReason FailureOf(RunState state) {
  switch (state) {
    case RunState::kCancelled:
      return FailureReason::kCancelled;
    case RunState::kInvalidRequest:
      return FailureReason::kInvalidRequest;
    case RunState::kSolverFailure:
      return FailureReason::kSolverFailure;
    case RunState::kInternalError:
      return FailureReason::kInternalError;
    default:
      return FailureReason::kNone;
  }
}

bool OverBudget(const AssessmentInput& input) {
  return input.measured.wall_time_seconds > input.budget.wall_time_seconds ||
         input.measured.peak_memory_bytes > input.budget.memory_bytes;
}

// The outcome of a completed run from the judged QoIs (precedence 3 to 6
// of Assess()).
Outcome CompletedOutcome(const AssessmentInput& input,
                         std::span<const QoiVerdict> qois) {
  if (OverBudget(input)) {
    return Outcome::kBudgetExceeded;
  }
  bool unavailable = false;
  for (const QoiVerdict& qoi : qois) {
    if (!qoi.met.has_value()) {
      unavailable = true;
    } else if (!*qoi.met) {
      return Outcome::kTargetMissed;
    }
  }
  return unavailable ? Outcome::kAssessmentUnavailable : Outcome::kTargetMet;
}

}  // namespace
}  // namespace internal_engine_assess

std::span<const Outcome> AssessOutcomes() noexcept {
  return internal_engine_assess::kOutcomes;
}

std::string_view OutcomeName(Outcome outcome) noexcept {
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
  return {};
}

std::string_view FailureReasonName(FailureReason reason) noexcept {
  switch (reason) {
    case FailureReason::kNone:
      return {};
    case FailureReason::kCancelled:
      return "cancelled";
    case FailureReason::kInvalidRequest:
      return "invalid_request";
    case FailureReason::kSolverFailure:
      return "solver_failure";
    case FailureReason::kInternalError:
      return "internal_error";
  }
  return {};
}

std::string_view EvidenceClassName(EvidenceClass evidence_class) noexcept {
  switch (evidence_class) {
    case EvidenceClass::kPrediction:
      return "Prediction";
    case EvidenceClass::kIndicator:
      return "Indicator";
    case EvidenceClass::kPosteriorEstimate:
      return "Posterior estimate";
    case EvidenceClass::kCertifiedBound:
      return "Certified bound";
    case EvidenceClass::kReferenceError:
      return "Reference error";
  }
  return {};
}

Status Assess(const AssessmentInput& input, std::span<QoiVerdict> qoi_verdicts,
              Verdict& verdict) noexcept {
  namespace ia = internal_engine_assess;
  Status status = ia::CheckInput(input, qoi_verdicts.size());
  if (!status.ok()) {
    return status;
  }
  if (input.state != RunState::kCompleted) {
    for (QoiVerdict& qoi : qoi_verdicts) {
      qoi = {QoiFinding::kNotAssessed, std::nullopt};
    }
    const FailureReason reason = ia::FailureOf(input.state);
    if (reason != FailureReason::kNone) {
      verdict = {Outcome::kFailed, reason};
    } else if (input.state == RunState::kInfeasible) {
      verdict = {Outcome::kInfeasible, FailureReason::kNone};
    } else {  // kStoppedByBudget
      verdict = {Outcome::kBudgetExceeded, FailureReason::kNone};
    }
    return Status::Ok();
  }
  for (std::size_t i = 0; i < qoi_verdicts.size(); ++i) {
    qoi_verdicts[i] = ia::Judge(input.qois[i]);
  }
  verdict = {ia::CompletedOutcome(input, qoi_verdicts), FailureReason::kNone};
  return Status::Ok();
}

}  // namespace imce
