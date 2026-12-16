// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.estimate.no_exceptions: the
// public headers of kernels.estimate, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <cstdint>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  Result<EstimateWorkspace> workspace = CreateEstimateWorkspace(2);
  if (!workspace.ok()) {
    return workspace.status();
  }
  auto observe = [](std::int64_t steps, const ObservationView& out) noexcept {
    for (extent_t i = 0; i < out.size(); ++i) {
      out(i) = 1.0 / static_cast<double>(steps);
    }
    return Status::Ok();
  };
  StepDoublingRequest request;
  request.order = 1;
  request.coarse_steps = 10;
  request.coarse_stable = true;
  request.fine_stable = true;
  ErrorAssessment assessment;
  EstimateWork work;
  Status status =
      EstimateStepDoubling(request, observe, *workspace, assessment, work);
  if (!status.ok()) {
    return status;
  }
  if (!assessment.available() || !assessment.estimate().has_value() ||
      !assessment.difference().has_value() ||
      assessment.reason() != UnavailableReason::kNone ||
      ErrorAssessment::Unavailable(UnavailableReason::kNoOrder).available() ||
      work.observations != 2 || work.observed_values != 4 ||
      work.assessments != 1 || work.unavailable != 0) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
