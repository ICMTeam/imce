// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.run.no_exceptions: the
// public header of engine.run, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <span>
#include <string_view>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  const std::string_view devices[] = {"cpu"};
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  OdeRunRequest request;
  request.model.epsilon = 1.0;
  request.devices = devices;
  request.targets = targets;
  request.budget.wall_time_seconds = 1.0;
  request.budget.memory_bytes = 1;
  RunCancellation cancellation;
  cancellation.Request();
  RunControl control;
  control.cancellation = &cancellation;
  const Result<OdeRunResult> result =
      RunOde(std::span<const MethodCard>(), request, control);
  if (!result.ok() || !cancellation.requested() ||
      RunEventSchemaVersion().empty() || RunEventKinds().empty() ||
      RunEventKindName(RunEventKind::kSolved).empty() ||
      RunEventFields().empty() || RunPhases().empty() ||
      RunPhaseName(RunPhase::kSolve).empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
