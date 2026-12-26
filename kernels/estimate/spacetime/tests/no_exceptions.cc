// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.kernels.estimate.spacetime.no_exceptions: the public header of
// kernels.estimate.spacetime, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation umbrella
// provides the foundation types the calls use.
#include <cstdint>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  Result<SpaceTimeWorkspace> workspace = CreateSpaceTimeWorkspace(1);
  if (!workspace.ok()) {
    return workspace.status();
  }
  auto observe = [](std::int64_t cells, std::int64_t steps,
                    const ObservationView& out, double& algebraic) noexcept {
    out(0) = (1.0 / static_cast<double>(cells * cells)) +
             (1.0 / static_cast<double>(steps));
    algebraic = 0.0;
    return Status::Ok();
  };
  SpaceTimeWork work;
  SpaceTimeRequest request;
  request.space_order = 2;
  request.time_order = 1;
  request.coarse_cells = 4;
  request.coarse_steps = 4;
  SpaceTimeAssessment assessment;
  Status status =
      EstimateSpaceTime(request, observe, *workspace, assessment, work);
  if (!status.ok()) {
    return status;
  }
  SpaceTimeControlRequest control;
  control.estimate = request;
  control.tolerance = 1e-3;
  control.max_cells = 1024;
  control.max_steps = 1024;
  SpaceTimeControlResult result;
  status = ControlSpaceTime(control, observe, *workspace, result, work);
  if (!status.ok()) {
    return status;
  }
  const SpaceTimeAssessment made =
      SpaceTimeAssessment::Make(assessment.space(), assessment.time(), 0.0);
  return made.available() ? Status::Ok()
                          : Status(ErrorCode::kNumerical, "unavailable");
}

}  // namespace
}  // namespace imce
