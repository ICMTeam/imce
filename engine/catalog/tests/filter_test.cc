// SPDX-License-Identifier: Apache-2.0
// engine.catalog: the applicability filter. Each row is a card and a query
// with the decision derived here by hand: the reason (model, device, no
// estimator that can establish a target, no applicable estimator, or
// admitted) and, for an admitted card, the smallest uniform number of
// steps at which an estimator applies. The queries use powers of two, so
// each threshold follows from the arithmetic (the step over the scale
// (L / n) / epsilon is exact at the thresholds): with L = 1 and epsilon = 2^-10
// the step over the scale is 1024 / n, so `step_over_scale le 2` first holds at
// n = 512 and `lt 2` at n = 513.
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "catalog_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

using internal_engine_catalog_test::ReadText;
using internal_engine_catalog_test::Repository;

constexpr double kEpsilon = 1.0 / 1024.0;  // 2^-10
constexpr std::string_view kCpu[] = {"cpu"};
constexpr std::string_view kCuda[] = {"cuda"};
constexpr std::string_view kBoth[] = {"cuda", "cpu"};

// A card with the given models, devices and estimators (JSON text).
MethodCard Card(std::string_view models, std::string_view devices,
                std::string_view estimators) {
  const std::string text =
      std::string(R"({"contract": "method_card", "version": "0.1.0",
      "id": "test.card", "name": "Test", "family": "ode", "models": )") +
      std::string(models) + R"(, "scheme": "implicit", "order": 1,
      "stability": {"kind": "unconditional"},
      "work_per_step": {"rhs_evaluations": 1, "jacobian_evaluations": 1,
                        "nonlinear_solves": 1},
      "estimators": )" +
      std::string(estimators) + R"(, "devices": )" + std::string(devices) + "}";
  const Result<MethodCard> card = ReadMethodCard(text);
  EXPECT_TRUE(card.ok()) << card.status().message() << "\n" << text;
  return card.ok() ? *card : MethodCard();
}

// One estimator of the given class and conditions (JSON text).
std::string Estimator(std::string_view evidence_class,
                      std::string_view conditions) {
  return std::string(R"({"id": "global_step_doubling", "evidence_class": ")") +
         std::string(evidence_class) +
         R"(", "acts_on": "observation_operator", "safety_factor": 1,
         "applicability": )" +
         std::string(conditions) + "}";
}

std::string Condition(std::string_view id, std::string_view quantity,
                      std::string_view relation, std::string_view value) {
  return std::string(R"({"id": ")") + std::string(id) + R"(", "quantity": ")" +
         std::string(quantity) + R"(", "relation": ")" + std::string(relation) +
         R"(", "value": )" + std::string(value) + "}";
}

std::string One(std::string_view evidence_class, std::string_view quantity,
                std::string_view relation, std::string_view value) {
  return "[" +
         Estimator(evidence_class,
                   "[" + Condition("c", quantity, relation, value) + "]") +
         "]";
}

MethodCard Fixture(std::string_view name) {
  const Result<MethodCard> card = ReadMethodCard(ReadText(
      Repository(std::string("contracts/fixtures/0.1.0/valid/method_card/") +
                 std::string(name))));
  EXPECT_TRUE(card.ok()) << name;
  return card.ok() ? *card : MethodCard();
}

constexpr PredicateRelation kLt = PredicateRelation::kLt;
constexpr PredicateRelation kLe = PredicateRelation::kLe;
constexpr PredicateRelation kGe = PredicateRelation::kGe;
constexpr PredicateRelation kGt = PredicateRelation::kGt;

CardPredicate Steps(std::string_view id, PredicateRelation relation,
                    double value) {
  return {std::string(id), PredicateQuantity::kSteps, relation, value};
}

// The backward Euler card with the given estimators.
MethodCard WithEstimators(std::vector<CardEstimator> estimators) {
  MethodCard card = Fixture("backward_euler.json");
  card.estimators = std::move(estimators);
  return card;
}

struct Row {
  std::string_view name;
  MethodCard card;
  std::string_view model;
  double epsilon;
  double length;
  std::span<const std::string_view> devices;
  CardFilterReason reason;
  std::optional<std::uint64_t> steps;  // for an admitted card
};

constexpr std::string_view kPosterior = "Posterior estimate";

std::vector<Row> M1Rows() {
  return {
      // The three M1 cards on L = 1, epsilon = 2^-10, cpu.
      {"backward Euler: steps ge 2", Fixture("backward_euler.json"),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 2},
      {"forward Euler: 1024 / n le 2 and n ge 2", Fixture("forward_euler.json"),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 512},
      {"Heun-Euler: 1024 / n le 2 and n ge 2", Fixture("heun_euler_21.json"),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 512},
      {"forward Euler on epsilon = 1: n ge 2 alone binds",
       Fixture("forward_euler.json"), "relaxation", 1.0, 1.0, kBoth,
       CardFilterReason::kAdmitted, 2},
  };
}

std::vector<Row> ModelDeviceRows() {
  const std::string models = R"(["relaxation"])";
  return {
      // Model and device.
      {"another model", Fixture("backward_euler.json"), "heat", kEpsilon, 1.0,
       kCpu, CardFilterReason::kModel, std::nullopt},
      {"no device of the budget", Fixture("backward_euler.json"), "relaxation",
       kEpsilon, 1.0, kCuda, CardFilterReason::kDevice, std::nullopt},
      {"model is decided before device", Fixture("backward_euler.json"), "heat",
       kEpsilon, 1.0, kCuda, CardFilterReason::kModel, std::nullopt},
      {"a cuda card on a cuda budget",
       Card(models, R"(["cuda"])", One(kPosterior, "steps", "ge", "1")),
       "relaxation", kEpsilon, 1.0, kBoth, CardFilterReason::kAdmitted, 1},
  };
}

std::vector<Row> EvidenceRows() {
  const std::string models = R"(["relaxation"])";
  const std::string cpu = R"(["cpu"])";
  return {
      // Evidence classes: only a posterior estimate or a certified bound
      // can establish a target.
      {"indicator only",
       Card(models, cpu, One("Indicator", "steps", "ge", "1")), "relaxation",
       kEpsilon, 1.0, kCpu, CardFilterReason::kNoTargetEvidence, std::nullopt},
      {"prediction only",
       Card(models, cpu, One("Prediction", "steps", "ge", "1")), "relaxation",
       kEpsilon, 1.0, kCpu, CardFilterReason::kNoTargetEvidence, std::nullopt},
      {"reference error only",
       Card(models, cpu, One("Reference error", "steps", "ge", "1")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kNoTargetEvidence,
       std::nullopt},
      {"certified bound",
       Card(models, cpu, One("Certified bound", "steps", "ge", "3")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 3},
      {"device is decided before evidence",
       Card(models, cpu, One("Indicator", "steps", "ge", "1")), "relaxation",
       kEpsilon, 1.0, kCuda, CardFilterReason::kDevice, std::nullopt},
  };
}

std::vector<Row> PredicateRows() {
  const std::string models = R"(["relaxation"])";
  const std::string cpu = R"(["cpu"])";
  return {
      // Applicability predicates.
      {"steps le 1 and ge 2 never hold together",
       Card(models, cpu,
            "[" +
                Estimator(kPosterior,
                          "[" + Condition("a", "steps", "le", "1") + "," +
                              Condition("b", "steps", "ge", "2") + "]") +
                "]"),
       "relaxation", kEpsilon, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
      {"step over scale ge 4 but at most L / epsilon = 2",
       Card(models, cpu, One(kPosterior, "step_over_scale", "ge", "4")),
       "relaxation", 0.5, 1.0, kCpu, CardFilterReason::kNoApplicableEstimator,
       std::nullopt},
      {"step over scale ge 2 holds at n = 1 only",
       Card(models, cpu, One(kPosterior, "step_over_scale", "ge", "2")),
       "relaxation", 0.5, 1.0, kCpu, CardFilterReason::kAdmitted, 1},
      {"step over scale gt 2 never holds",
       Card(models, cpu, One(kPosterior, "step_over_scale", "gt", "2")),
       "relaxation", 0.5, 1.0, kCpu, CardFilterReason::kNoApplicableEstimator,
       std::nullopt},
      {"step over scale lt 2: n = 513",
       Card(models, cpu, One(kPosterior, "step_over_scale", "lt", "2")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 513},
      {"step over scale le 2: n = 512",
       Card(models, cpu, One(kPosterior, "step_over_scale", "le", "2")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 512},
      {"steps gt 2.5: n = 3",
       Card(models, cpu, One(kPosterior, "steps", "gt", "2.5")), "relaxation",
       kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 3},
      {"steps lt 1 never holds",
       Card(models, cpu, One(kPosterior, "steps", "lt", "1")), "relaxation",
       kEpsilon, 1.0, kCpu, CardFilterReason::kNoApplicableEstimator,
       std::nullopt},
      {"steps lt 3 and step over scale le 2 need n < 3 and n >= 512",
       Card(models, cpu,
            "[" +
                Estimator(kPosterior,
                          "[" + Condition("a", "steps", "lt", "3") + "," +
                              Condition("b", "step_over_scale", "le", "2") +
                              "]") +
                "]"),
       "relaxation", kEpsilon, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
      {"n >= 2^59 is beyond 2^53 steps",
       Card(models, cpu, One(kPosterior, "step_over_scale", "le", "2")),
       "relaxation", 1.0 / 1152921504606846976.0 /* 2^-60 */, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
      {"n = 2^53 exactly is considered",
       Card(models, cpu, One(kPosterior, "step_over_scale", "le", "1")),
       "relaxation", 1.0 / 9007199254740992.0 /* 2^-53 */, 1.0, kCpu,
       CardFilterReason::kAdmitted, std::uint64_t{1} << 53U},
      {"steps ge 2^53 + 2 is beyond the range",
       Card(models, cpu, One(kPosterior, "steps", "ge", "9007199254740994")),
       "relaxation", kEpsilon, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
  };
}

std::vector<Row> ExactThresholdRows() {
  const std::string models = R"(["relaxation"])";
  const std::string cpu = R"(["cpu"])";
  return {
      // Exact thresholds: each row's decision differs from the one the
      // nearest double of the threshold would give (ADR 0005).
      {"steps ge 2^53 + 1, which rounds to 2^53, is beyond the range",
       Card(models, cpu, One(kPosterior, "steps", "ge", "9007199254740993")),
       "relaxation", kEpsilon, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
      {"steps lt 2.00000000000000001 holds at n = 2",
       Card(models, cpu,
            "[" +
                Estimator(
                    kPosterior,
                    "[" + Condition("a", "steps", "ge", "2") + "," +
                        Condition("b", "steps", "lt", "2.00000000000000001") +
                        "]") +
                "]"),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 2},
      {"steps gt 2.99999999999999999: n = 3",
       Card(models, cpu, One(kPosterior, "steps", "gt", "2.99999999999999999")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 3},
      {"step over scale le 1.99999999999999999: n = 513",
       Card(models, cpu,
            One(kPosterior, "step_over_scale", "le", "1.99999999999999999")),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 513},
  };
}

std::vector<Row> SeveralEstimatorRows() {
  return {
      // Contract 0.1.0 has one estimator id, so cards with several
      // estimators are built as structures.
      {"the smallest n over usable estimators",
       WithEstimators({{"a", std::string(kPosterior), {Steps("a", kGe, 7)}, 1},
                       {"b", "Certified bound", {Steps("b", kGe, 5)}, 1},
                       {"c", "Indicator", {Steps("c", kGe, 1)}, 1}}),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 5},
      {"an inapplicable estimator beside an applicable one",
       WithEstimators(
           {{"a", std::string(kPosterior), {Steps("a", kLt, 1)}, 1},
            {"b", std::string(kPosterior), {Steps("b", kGe, 4)}, 1}}),
       "relaxation", kEpsilon, 1.0, kCpu, CardFilterReason::kAdmitted, 4},
      {"two estimators, neither applicable",
       WithEstimators({{"a", std::string(kPosterior), {Steps("a", kLt, 1)}, 1},
                       {"b",
                        "Certified bound",
                        {Steps("b", kGe, 2), Steps("c", kLe, 1)},
                        1}}),
       "relaxation", kEpsilon, 1.0, kCpu,
       CardFilterReason::kNoApplicableEstimator, std::nullopt},
  };
}

std::vector<Row> Rows() {
  std::vector<Row> rows;
  for (std::vector<Row> (*group)() :
       {M1Rows, ModelDeviceRows, EvidenceRows, PredicateRows,
        ExactThresholdRows, SeveralEstimatorRows}) {
    for (Row& row : group()) {
      rows.push_back(std::move(row));
    }
  }
  return rows;
}

TEST(CatalogFilter, EachRowHasItsHandDerivedDecision) {
  const std::vector<Row> rows = Rows();
  for (const Row& row : rows) {
    SCOPED_TRACE(std::string(row.name));
    const CardQuery query{row.model, row.epsilon, row.length, row.devices};
    const Result<std::vector<CardDecision>> decisions =
        FilterMethodCards(std::span<const MethodCard>(&row.card, 1), query);
    ASSERT_TRUE(decisions.ok()) << decisions.status().message();
    ASSERT_EQ(decisions->size(), 1U);
    const CardDecision& decision = (*decisions)[0];
    EXPECT_EQ(decision.card, row.card.id);
    EXPECT_EQ(decision.reason, row.reason);
    EXPECT_EQ(decision.first_applicable_steps, row.steps);
    if (row.reason == CardFilterReason::kAdmitted) {
      EXPECT_TRUE(decision.explanation.empty());
    } else {
      EXPECT_FALSE(decision.explanation.empty());
    }
  }
}

TEST(CatalogFilter, DecidesEveryCardInOrder) {
  const std::vector<MethodCard> cards = {Fixture("heun_euler_21.json"),
                                         Fixture("backward_euler.json"),
                                         Fixture("forward_euler.json")};
  const CardQuery query{"relaxation", kEpsilon, 1.0, kCuda};
  const Result<std::vector<CardDecision>> decisions =
      FilterMethodCards(cards, query);
  ASSERT_TRUE(decisions.ok());
  ASSERT_EQ(decisions->size(), 3U);
  EXPECT_EQ((*decisions)[0].card, "ode.heun_euler_21");
  EXPECT_EQ((*decisions)[1].card, "ode.backward_euler");
  EXPECT_EQ((*decisions)[2].card, "ode.forward_euler");
  for (const CardDecision& decision : *decisions) {
    EXPECT_EQ(decision.reason, CardFilterReason::kDevice);
    EXPECT_NE(decision.explanation.find("cpu"), std::string::npos)
        << decision.explanation;
  }
  // No card: no decision.
  const Result<std::vector<CardDecision>> none =
      FilterMethodCards(std::span<const MethodCard>(), query);
  ASSERT_TRUE(none.ok());
  EXPECT_TRUE(none->empty());
}

TEST(CatalogFilter, ExplanationsNameWhatFailed) {
  const MethodCard card =
      Card(R"(["relaxation"])", R"(["cpu"])",
           "[" +
               Estimator(kPosterior,
                         "[" + Condition("never", "steps", "lt", "1") + "]") +
               "]");
  const CardQuery query{"relaxation", kEpsilon, 1.0, kCpu};
  const Result<std::vector<CardDecision>> decisions =
      FilterMethodCards(std::span<const MethodCard>(&card, 1), query);
  ASSERT_TRUE(decisions.ok());
  EXPECT_NE((*decisions)[0].explanation.find("never"), std::string::npos)
      << (*decisions)[0].explanation;
  const CardQuery heat{"heat", kEpsilon, 1.0, kCpu};
  const Result<std::vector<CardDecision>> model =
      FilterMethodCards(std::span<const MethodCard>(&card, 1), heat);
  ASSERT_TRUE(model.ok());
  EXPECT_NE((*model)[0].explanation.find("heat"), std::string::npos);
  EXPECT_EQ(CardFilterReasonName(CardFilterReason::kAdmitted), "");
  EXPECT_EQ(CardFilterReasonName(CardFilterReason::kModel), "model");
  EXPECT_EQ(CardFilterReasonName(CardFilterReason::kDevice), "device");
  EXPECT_EQ(CardFilterReasonName(CardFilterReason::kNoTargetEvidence),
            "no_target_evidence");
  EXPECT_EQ(CardFilterReasonName(CardFilterReason::kNoApplicableEstimator),
            "no_applicable_estimator");
}

TEST(CatalogFilter, RefusesAnInvalidQuery) {
  const MethodCard card = Fixture("backward_euler.json");
  const std::span<const MethodCard> cards(&card, 1);
  const double inf = std::numeric_limits<double>::infinity();
  const std::vector<CardQuery> queries = {
      {"", kEpsilon, 1.0, kCpu},           {"relaxation", 0.0, 1.0, kCpu},
      {"relaxation", -1.0, 1.0, kCpu},     {"relaxation", inf, 1.0, kCpu},
      {"relaxation", kEpsilon, 0.0, kCpu}, {"relaxation", kEpsilon, inf, kCpu},
      {"relaxation", kEpsilon, 1.0, {}},
  };
  for (const CardQuery& query : queries) {
    const Result<std::vector<CardDecision>> decisions =
        FilterMethodCards(cards, query);
    ASSERT_FALSE(decisions.ok());
    EXPECT_EQ(decisions.status().code(), ErrorCode::kInvalidArgument);
  }
}

// The rounding of a condition's value is the sign of the exact value minus
// its nearest double: 2.00000000000000001 and 1.99999999999999999 round to
// 2, 2^53 + 1 rounds to 2^53 (ties to even), and the double nearest 0.1 is
// 0.1000000000000000055511151231257827..., above 0.1; 1e-320 rounds down to
// the subnormal 2024 * 2^-1074 (1e-320 / 2^-1074 = 2024.02...).
TEST(CatalogFilter, ConditionsKeepTheRoundingOfTheirValue) {
  const std::vector<std::pair<std::string_view, int>> cases = {
      {"2", 0},
      {"2.0", 0},
      {"2.00000000000000001", 1},
      {"1.99999999999999999", -1},
      {"9007199254740993", 1},
      {"9007199254740992", 0},
      {"0.1", -1},
      {"-0.1", 1},
      {"0.5", 0},
      {"-0", 0},
      {"1e-320", 1},
  };
  for (const auto& [text, rounding] : cases) {
    SCOPED_TRACE(std::string(text));
    const MethodCard card =
        Card(R"(["relaxation"])", R"(["cpu"])",
             One(kPosterior, "step_over_scale", "le", text));
    ASSERT_EQ(card.estimators.size(), 1U);
    ASSERT_EQ(card.estimators[0].applicability.size(), 1U);
    EXPECT_EQ(card.estimators[0].applicability[0].rounding, rounding);
  }
}

TEST(CatalogFilter, PredicateRelationsAtTheirBoundary) {
  const auto holds = [](PredicateQuantity quantity, PredicateRelation relation,
                        double value, std::uint64_t steps, double ratio) {
    return PredicateHolds(CardPredicate{"p", quantity, relation, value}, steps,
                          ratio);
  };
  constexpr PredicateQuantity kR = PredicateQuantity::kStepOverScale;
  constexpr PredicateQuantity kN = PredicateQuantity::kSteps;
  EXPECT_FALSE(holds(kR, kLt, 2.0, 1, 2.0));
  EXPECT_TRUE(holds(kR, kLe, 2.0, 1, 2.0));
  EXPECT_TRUE(holds(kR, kGe, 2.0, 1, 2.0));
  EXPECT_FALSE(holds(kR, kGt, 2.0, 1, 2.0));
  EXPECT_TRUE(holds(kR, kLt, 2.0, 1, 1.5));
  EXPECT_TRUE(holds(kR, kGt, 2.0, 1, 2.5));
  EXPECT_FALSE(holds(kN, kLt, 3.0, 3, 100.0));
  EXPECT_TRUE(holds(kN, kLe, 3.0, 3, 100.0));
  EXPECT_TRUE(holds(kN, kGe, 3.0, 3, 0.0));
  EXPECT_FALSE(holds(kN, kGt, 3.0, 3, 0.0));
  // A rounded value: 2^53 + 1, which rounds down to 2^53 (rounding 1).
  const CardPredicate above{"p", kN, kGe, 9007199254740992.0, 1};
  EXPECT_FALSE(PredicateHolds(above, std::uint64_t{1} << 53U, 0.0));
  const CardPredicate below{"p", kR, kLe, 2.0, -1};
  EXPECT_FALSE(PredicateHolds(below, 1, 2.0));
  EXPECT_TRUE(PredicateHolds(below, 1, 1.9999999999999998));
  const CardPredicate invalid{"p", kR, kLe, 2.0, 2};
  EXPECT_FALSE(PredicateHolds(invalid, 1, 1.0));
  // StepOverScale: (L / n) / epsilon.
  EXPECT_EQ(StepOverScale(1.0, 0.25, 2), 2.0);
  EXPECT_EQ(StepOverScale(1.0, kEpsilon, 512), 2.0);
  EXPECT_EQ(StepOverScale(3.0, 0.5, 4), 1.5);
  // FirstApplicableSteps refuses a length or epsilon that is not finite
  // and positive.
  const MethodCard card = Fixture("backward_euler.json");
  EXPECT_EQ(FirstApplicableSteps(card.estimators[0], 1.0, kEpsilon),
            std::uint64_t{2});
  EXPECT_FALSE(FirstApplicableSteps(card.estimators[0], 0.0, kEpsilon));
  EXPECT_FALSE(FirstApplicableSteps(card.estimators[0], 1.0, -1.0));
}

}  // namespace
}  // namespace imce
