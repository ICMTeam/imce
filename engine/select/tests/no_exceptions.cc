// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.select.no_exceptions: the
// public header of engine.select, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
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
  OdeSelectQuery query;
  query.model = "relaxation";
  query.devices = devices;
  query.targets = targets;
  const Result<OdeSelection> selection =
      SelectOde(std::span<const MethodCard>(), query);
  const Result<OdeWorkCounts> work = PredictOdeWork(MethodCard(), 1);
  if (!selection.ok() || !work.ok() ||
      WeightedWork(*work, OdeWorkWeights()) < 0.0 ||
      OdeWorkWeightsSource().empty() || OdeRuleNewtonIterations() == 0 ||
      OdeRuleLadder().base == 0 || OdeRuleConstants().empty() ||
      SelectRegime(1.0) != 1 || SelectionEstimators().empty() ||
      SelectionEstimatorOf("global_step_doubling").empty() ||
      SelectQoiName(SelectQoi::kEndpoint).empty() ||
      SelectExclusionName(SelectExclusion::kUnstable).empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
