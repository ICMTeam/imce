// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.run.adapter.no_exceptions:
// the public header of the adapter, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <memory>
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
  Result<std::unique_ptr<OdeFamily>> family = OdeFamily::Create(
      std::span<const MethodCard>(), request, OdeFamilyOptions{});
  if (!family.ok()) {
    return family.status();
  }
  RunCancellation cancellation;
  cancellation.Request();
  FamilyRequest run;
  run.budget.wall_time_seconds = 1.0;
  run.budget.memory_bytes = 1;
  FamilyControl control;
  control.cancellation = &cancellation;
  const Result<FamilyRunResult> result = RunFamily(**family, run, control);
  if (!result.ok()) {
    return result.status();
  }
  RunControl ode_control;
  ode_control.cancellation = &cancellation;
  const Result<OdeRunResult> converted =
      RunOdeFamily(std::span<const MethodCard>(), request, ode_control);
  FamilyWork work;
  if (!converted.ok() || !AddFamilyWork(work, work).ok() ||
      WeighFamilyWork(work, std::span<const double>()) != 0.0 ||
      FamilyBasisName(FamilyBasis::kNoPrediction).empty() ||
      (*family)->attempts().size() != 0 || (*family)->selection().has_value()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
