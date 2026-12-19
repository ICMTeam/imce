// SPDX-License-Identifier: Apache-2.0
// The frozen rule (acceptance A1): the weights, their source and the
// constants compiled into engine.select are, bit for bit, those of
// engine/select/calibration/ode_rule.json (which fit_ode_rule.py --check,
// imce.engine.select.calibration, shows to be the fit of the calibration
// split of benchmark A); the weights are non-negative; the calibration
// names the reference file by its SHA-256 and the split; and every
// selection records the weights and their source.
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "select_test_util.h"

namespace imce {
namespace {

using internal_engine_select_test::Element;
using internal_engine_select_test::Has;
using internal_engine_select_test::Integer;
using internal_engine_select_test::Member;
using internal_engine_select_test::Number;
using internal_engine_select_test::OdeCards;
using internal_engine_select_test::ReadJson;
using internal_engine_select_test::Text;

constexpr std::string_view kRule = "engine/select/calibration/ode_rule.json";

std::uint64_t Bits(double value) { return std::bit_cast<std::uint64_t>(value); }

TEST(SelectRule, WeightsAreTheFrozenOnesWithTheirSource) {
  const Json rule = ReadJson(kRule);
  const Json& weights = Member(rule, "weights");
  const WorkWeights compiled = OdeWorkWeights();
  EXPECT_EQ(Bits(compiled.rhs_evaluations),
            Bits(Number(Member(weights, "rhs_evaluations"))));
  EXPECT_EQ(Bits(compiled.jacobian_evaluations),
            Bits(Number(Member(weights, "jacobian_evaluations"))));
  EXPECT_EQ(Bits(compiled.linear_solves),
            Bits(Number(Member(weights, "linear_solves"))));
  EXPECT_GE(compiled.rhs_evaluations, 0.0);
  EXPECT_GE(compiled.jacobian_evaluations, 0.0);
  EXPECT_GE(compiled.linear_solves, 0.0);
  EXPECT_EQ(OdeWorkWeightsSource(), Text(Member(weights, "source")));
  EXPECT_NE(OdeWorkWeightsSource().find("before any selection trial"),
            std::string_view::npos);
  EXPECT_EQ(OdeRuleNewtonIterations(),
            static_cast<std::uint64_t>(
                Integer(Member(rule, "newton_iterations_per_solve"))));
  EXPECT_FALSE(Text(Member(rule, "newton_source")).empty());
  const StepLadder ladder = OdeRuleLadder();
  EXPECT_EQ(ladder.base, static_cast<std::uint64_t>(
                             Integer(Member(Member(rule, "ladder"), "base"))));
  EXPECT_EQ(ladder.k_max, static_cast<std::uint64_t>(Integer(
                              Member(Member(rule, "ladder"), "k_max"))));
}

TEST(SelectRule, CalibrationNamesTheReferenceAndTheSplit) {
  const Json rule = ReadJson(kRule);
  const Json& calibration = Member(rule, "calibration");
  EXPECT_EQ(Text(Member(calibration, "source")),
            "benchmarks/references/A/expected.json");
  EXPECT_EQ(Text(Member(calibration, "split")), "calibration");
  // The SHA-256 of expected.json stated by research/interfaces/ref-A.json.
  const Json ref_a = ReadJson("research/interfaces/ref-A.json");
  EXPECT_TRUE(Has(ref_a, "files"));
  EXPECT_EQ(Text(Member(calibration, "sha256")),
            Text(Member(Member(ref_a, "files"), "expected.json")));
}

TEST(SelectRule, ConstantsAreTheFrozenOnes) {
  const Json rule = ReadJson(kRule);
  const Json& constants = Member(rule, "constants");
  const std::span<const OdeRuleEntry> compiled = OdeRuleConstants();
  ASSERT_EQ(compiled.size(), constants.size());
  constexpr std::string_view kRegimes[] = {"non_stiff", "near_one", "stiff"};
  for (std::size_t i = 0; i < compiled.size(); ++i) {
    const Json& entry = Element(constants, i);
    const OdeRuleEntry& mine = compiled[i];
    SCOPED_TRACE(Text(Member(entry, "card")));
    EXPECT_EQ(mine.card, Text(Member(entry, "card")));
    EXPECT_EQ(SelectQoiName(mine.qoi), Text(Member(entry, "qoi")));
    EXPECT_EQ(mine.order,
              static_cast<std::uint64_t>(Integer(Member(entry, "order"))));
    const Json& nodes = Member(entry, "asymptotic");
    ASSERT_EQ(mine.nodes, nodes.size());
    for (std::size_t j = 0; j < mine.nodes; ++j) {
      EXPECT_EQ(Bits(mine.asymptotic.at(j)[0]),
                Bits(Number(Element(Element(nodes, j), 0))));
      EXPECT_EQ(Bits(mine.asymptotic.at(j)[1]),
                Bits(Number(Element(Element(nodes, j), 1))));
      EXPECT_GT(mine.asymptotic.at(j)[1], 0.0);
      if (j > 0) {
        EXPECT_LT(mine.asymptotic.at(j - 1)[0], mine.asymptotic.at(j)[0]);
      }
    }
    const Json& factors = Member(entry, "regime_factor");
    for (std::size_t r = 0; r < kSelectRegimes; ++r) {
      const Json& factor = Member(factors, kRegimes[r]);
      if (factor.kind() == JsonKind::kNull) {
        EXPECT_EQ(mine.regime_factor.at(r), kNoFactor);
      } else {
        EXPECT_EQ(Bits(mine.regime_factor.at(r)), Bits(Number(factor)));
        EXPECT_GT(mine.regime_factor.at(r), 0.0);
      }
    }
    // F(non-stiff) is 1 by construction.
    EXPECT_EQ(mine.regime_factor[0], 1.0);
  }
}

TEST(SelectRule, EverySelectionRecordsTheWeightsAndTheirSource) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::string_view devices[] = {"cpu"};
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  OdeSelectQuery query;
  query.model = "relaxation";
  query.devices = devices;
  query.targets = targets;
  const Result<OdeSelection> selection = SelectOde(cards, query);
  ASSERT_TRUE(selection.ok()) << selection.status().message();
  EXPECT_EQ(Bits(selection->weights.rhs_evaluations),
            Bits(OdeWorkWeights().rhs_evaluations));
  EXPECT_EQ(Bits(selection->weights.jacobian_evaluations),
            Bits(OdeWorkWeights().jacobian_evaluations));
  EXPECT_EQ(Bits(selection->weights.linear_solves),
            Bits(OdeWorkWeights().linear_solves));
  EXPECT_EQ(selection->weights_source, OdeWorkWeightsSource());
  // The weighted work of each candidate, computed here from the weights of
  // ode_rule.json and the counts (each a whole number of evaluations).
  const Json rule = ReadJson(kRule);
  const Json& weights = Member(rule, "weights");
  const double w_rhs = Number(Member(weights, "rhs_evaluations"));
  const double w_jac = Number(Member(weights, "jacobian_evaluations"));
  const double w_lin = Number(Member(weights, "linear_solves"));
  ASSERT_EQ(selection->candidates.size(), 3 * (OdeRuleLadder().k_max + 1));
  for (const OdeCandidate& candidate : selection->candidates) {
    const OdeWorkCounts& work = candidate.predicted_work;
    EXPECT_EQ(Bits(candidate.weighted_work),
              Bits((w_rhs * static_cast<double>(work.rhs_evaluations)) +
                   (w_jac * static_cast<double>(work.jacobian_evaluations)) +
                   (w_lin * static_cast<double>(work.linear_solves))));
    EXPECT_GT(work.steps, 0U);
  }
}

}  // namespace
}  // namespace imce
