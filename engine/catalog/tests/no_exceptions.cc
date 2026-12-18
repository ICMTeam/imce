// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.catalog.no_exceptions: the
// public header of engine.catalog, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  std::vector<RecordViolation> violations;
  if (ReadMethodCard("{}", &violations).ok() ||
      NormaliseMethodCard(RecordValue(), &violations).ok()) {
    return Status(ErrorCode::kInternal, "an empty document is not a card");
  }
  std::vector<CatalogViolation> catalog;
  if (LoadMethodCatalog(std::filesystem::path("missing"), &catalog).ok()) {
    return Status(ErrorCode::kInternal, "a missing directory has no card");
  }
  const CardPredicate predicate{"p", PredicateQuantity::kSteps,
                                PredicateRelation::kGe, 2.0};
  const CardEstimator estimator{"e", "Posterior estimate", {}, 1.0};
  const std::string_view devices[] = {"cpu"};
  const CardQuery query{"relaxation", 1.0, 1.0, devices};
  const Result<std::vector<CardDecision>> decisions =
      FilterMethodCards(std::span<const MethodCard>(), query);
  if (!decisions.ok() ||
      !PredicateHolds(predicate, 2, StepOverScale(1, 1, 2)) ||
      !FirstApplicableSteps(estimator, 1.0, 1.0) ||
      CardFilterReasonName(CardFilterReason::kModel).empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
