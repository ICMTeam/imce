// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.assess.no_exceptions: the
// public header of engine.assess, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation umbrella
// provides the foundation types the calls use.
#include <optional>
#include <span>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  const QoiEvidence evidence[] = {
      {1e-3, EvidenceClass::kPosteriorEstimate, true, 1e-4}};
  AssessmentInput input;
  input.budget = {10.0, 1024};
  input.qois = evidence;
  QoiVerdict qoi;
  Verdict verdict;
  Status status = Assess(input, std::span<QoiVerdict>(&qoi, 1), verdict);
  if (!status.ok()) {
    return status;
  }
  if (verdict.outcome != Outcome::kTargetMet || qoi.met != true ||
      AssessOutcomes().size() != 6 || OutcomeName(verdict.outcome).empty() ||
      !FailureReasonName(verdict.reason).empty() ||
      EvidenceClassName(EvidenceClass::kIndicator).empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
