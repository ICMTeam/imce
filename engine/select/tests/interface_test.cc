// SPDX-License-Identifier: Apache-2.0
// research/interfaces/select.json against engine.select (acceptance A3): the
// file lists exactly the estimators selection relies on
// (SelectionEstimators()); every candidate of a selection relies on one of
// them; the card estimator ids that map to one are exactly those of the
// cards in catalog/methods/ode; a card whose estimators map to none gets no
// candidate; and the weights and exclusions the file states are those of
// the code.
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "select_test_util.h"

namespace imce {
namespace {

using internal_engine_select_test::Member;
using internal_engine_select_test::Number;
using internal_engine_select_test::OdeCards;
using internal_engine_select_test::OutOfRange;
using internal_engine_select_test::ReadJson;
using internal_engine_select_test::Strings;

constexpr std::string_view kInterface = "research/interfaces/select.json";

std::vector<std::string> CodeEstimators() {
  std::vector<std::string> names;
  for (const std::string_view name : SelectionEstimators()) {
    names.emplace_back(name);
  }
  return names;
}

OdeSelection SelectFor(const std::vector<MethodCard>& cards) {
  const std::string_view devices[] = {"cpu"};
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-4},
                                  {SelectQoi::kSampledMax, 5e-3}};
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = 0.01;
  query.devices = devices;
  query.targets = targets;
  Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok()) << selection.status().message();
  return selection.ok() ? std::move(selection).value() : OdeSelection();
}

TEST(SelectInterface, ListsExactlyTheEstimatorsSelectionReliesOn) {
  const Json file = ReadJson(kInterface);
  EXPECT_EQ(Strings(Member(file, "estimators")), CodeEstimators());
  EXPECT_EQ(CodeEstimators(), std::vector<std::string>{"step_doubling"});
}

TEST(SelectInterface, EveryCandidateReliesOnAListedEstimator) {
  const std::vector<std::string> listed =
      Strings(Member(ReadJson(kInterface), "estimators"));
  const std::vector<MethodCard> cards = OdeCards();
  ASSERT_EQ(cards.size(), 3U);
  const OdeSelection selection = SelectFor(cards);
  ASSERT_EQ(selection.candidates.size(),
            cards.size() * (OdeRuleLadder().k_max + 1));
  std::set<std::string> used;
  for (const OdeCandidate& candidate : selection.candidates) {
    used.insert(candidate.estimator);
  }
  EXPECT_EQ(used, std::set<std::string>(listed.begin(), listed.end()));
  // The estimator ids of the M1 cards and what they map to.
  for (const MethodCard& card : cards) {
    for (const CardEstimator& estimator : card.estimators) {
      EXPECT_EQ(estimator.id, "global_step_doubling");
      EXPECT_EQ(SelectionEstimatorOf(estimator.id), "step_doubling");
    }
  }
  EXPECT_TRUE(SelectionEstimatorOf("embedded_difference").empty());
  EXPECT_TRUE(SelectionEstimatorOf("step_doubling").empty());
  EXPECT_TRUE(SelectionEstimatorOf("").empty());
}

TEST(SelectInterface, ACardWithNoListedEstimatorGetsNoCandidate) {
  std::vector<MethodCard> cards = OdeCards();
  ASSERT_EQ(cards.size(), 3U);
  cards[0].estimators[0].id = "embedded_difference";
  // A listed estimator of a class that cannot establish a target does not
  // count either: the filter refuses the card.
  cards[1].estimators[0].evidence_class = "Indicator";
  const OdeSelection selection = SelectFor(cards);
  EXPECT_EQ(selection.filter[0].reason, CardFilterReason::kAdmitted);
  EXPECT_EQ(selection.filter[1].reason, CardFilterReason::kNoTargetEvidence);
  ASSERT_EQ(selection.candidates.size(), OdeRuleLadder().k_max + 1);
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_EQ(candidate.card, cards[2].id);
    EXPECT_EQ(candidate.card_index, 2U);
  }
}

TEST(SelectInterface, WeightsAndExclusionsAreTheCodes) {
  const Json file = ReadJson(kInterface);
  const Json& weights = Member(file, "work_weights");
  EXPECT_EQ(Number(Member(weights, "rhs_evaluations")),
            OdeWorkWeights().rhs_evaluations);
  EXPECT_EQ(Number(Member(weights, "jacobian_evaluations")),
            OdeWorkWeights().jacobian_evaluations);
  EXPECT_EQ(Number(Member(weights, "linear_solves")),
            OdeWorkWeights().linear_solves);
  EXPECT_EQ(
      Strings(Member(file, "exclusions")),
      (std::vector<std::string>{
          std::string(SelectExclusionName(SelectExclusion::kNotApplicable)),
          std::string(SelectExclusionName(SelectExclusion::kUnstable)),
          std::string(
              SelectExclusionName(SelectExclusion::kOutsideCalibration)),
          std::string(SelectExclusionName(SelectExclusion::kPredictedMiss))}));
  EXPECT_TRUE(SelectExclusionName(SelectExclusion::kNone).empty());
  EXPECT_TRUE(SelectExclusionName(OutOfRange<SelectExclusion>(9)).empty());
}

}  // namespace
}  // namespace imce
