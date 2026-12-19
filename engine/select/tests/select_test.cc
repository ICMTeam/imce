// SPDX-License-Identifier: Apache-2.0
// SelectOde() and its parts on hand-derived cases: the predicted estimate
// at a calibrated scale and between two (from the constants of
// ode_rule.json and the formula of the header), the regime bounds, every
// exclusion, the choice of least weighted work and its ties, no choice,
// the predicted work of each card and its overflow, the recorded filter
// and the refusal of invalid queries.
#include "imce/engine/select/select.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "select_test_util.h"

namespace imce {
namespace {

using internal_engine_select_test::Element;
using internal_engine_select_test::Member;
using internal_engine_select_test::Number;
using internal_engine_select_test::OdeCards;
using internal_engine_select_test::OutOfRange;
using internal_engine_select_test::ReadJson;
using internal_engine_select_test::Text;

constexpr double kSafety = 2.198;  // the cards' safety factor

// The prediction multiplies four or five doubles (a few roundings of
// 2^-53 each): a relative 1e-15 bounds that. Between calibrated scales the
// log and exp of the interpolation add a few more roundings, amplified by
// the log of the constants (below 25): a relative 1e-12 bounds that.
constexpr double kProductTolerance = 1e-15;
constexpr double kInterpolationTolerance = 1e-12;

constexpr std::string_view kCpu[] = {"cpu"};

// A(eps) of ode_rule.json at a calibrated eps, and F of a regime.
double Constant(std::string_view card, std::string_view qoi, double eps) {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& constants = Member(rule, "constants");
  for (std::size_t i = 0; i < constants.size(); ++i) {
    const Json& entry = Element(constants, i);
    if (Text(Member(entry, "card")) == card &&
        Text(Member(entry, "qoi")) == qoi) {
      const Json& nodes = Member(entry, "asymptotic");
      for (std::size_t j = 0; j < nodes.size(); ++j) {
        if (Number(Element(Element(nodes, j), 0)) == eps) {
          return Number(Element(Element(nodes, j), 1));
        }
      }
    }
  }
  ADD_FAILURE() << card << " " << qoi << " " << eps;
  return std::nan("");
}

double Factor(std::string_view card, std::string_view qoi,
              std::string_view regime) {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& constants = Member(rule, "constants");
  for (std::size_t i = 0; i < constants.size(); ++i) {
    const Json& entry = Element(constants, i);
    if (Text(Member(entry, "card")) == card &&
        Text(Member(entry, "qoi")) == qoi) {
      return Number(Member(Member(entry, "regime_factor"), regime));
    }
  }
  ADD_FAILURE() << card << " " << qoi;
  return std::nan("");
}

OdeSelectQuery Query(double eps, std::span<const SelectTarget> targets) {
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = eps;
  query.devices = kCpu;
  query.targets = targets;
  return query;
}

OdeSelection Select(const std::vector<MethodCard>& cards,
                    const OdeSelectQuery& query) {
  Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok()) << selection.status().message();
  return selection.ok() ? std::move(selection).value() : OdeSelection();
}

const OdeCandidate* Find(const OdeSelection& selection, std::string_view card,
                         std::uint64_t steps) {
  for (const OdeCandidate& candidate : selection.candidates) {
    if (candidate.card == card && candidate.coarse_steps == steps) {
      return &candidate;
    }
  }
  ADD_FAILURE() << card << " " << steps;
  return nullptr;
}

// The chosen candidate of a selection that has one.
const OdeCandidate& Chosen(const OdeSelection& selection) {
  EXPECT_TRUE(selection.chosen.has_value());
  return selection.candidates.at(selection.chosen.value_or(0));
}

const MethodCard& Card(const std::vector<MethodCard>& cards,
                       std::string_view id) {
  for (const MethodCard& card : cards) {
    if (card.id == id) {
      return card;
    }
  }
  ADD_FAILURE() << id;
  return cards.front();
}

TEST(SelectOde, PredictsAtACalibratedScale) {
  // eps = 0.1, forward Euler, N = 10: r = (1/10)/0.1 = 1, near one; the
  // finer step is 1/20; eta = s A(0.1) F(near one) / 20.
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1.0},
                                  {SelectQoi::kSampledMax, 1.0}};
  const OdeSelection selection = Select(cards, Query(0.1, targets));
  const OdeCandidate* fe = Find(selection, "ode.forward_euler", 10);
  ASSERT_NE(fe, nullptr);
  EXPECT_EQ(fe->regime, 1U);
  ASSERT_EQ(fe->predicted_estimates.size(), 2U);
  const double endpoint =
      kSafety * Constant("ode.forward_euler", "endpoint", 0.1) *
      Factor("ode.forward_euler", "endpoint", "near_one") / 20.0;
  const double sampled =
      kSafety * Constant("ode.forward_euler", "sampled_max", 0.1) *
      Factor("ode.forward_euler", "sampled_max", "near_one") / 20.0;
  EXPECT_NEAR(fe->predicted_estimates[0], endpoint,
              kProductTolerance * endpoint);
  EXPECT_NEAR(fe->predicted_estimates[1], sampled, kProductTolerance * sampled);
  // Heun-Euler, order 2, N = 640 at eps = 0.1: r = 1/64, non-stiff, F = 1;
  // eta = s A (1/1280)^2.
  const OdeCandidate* heun = Find(selection, "ode.heun_euler_21", 640);
  ASSERT_NE(heun, nullptr);
  EXPECT_EQ(heun->regime, 0U);
  const double heun_endpoint = kSafety *
                               Constant("ode.heun_euler_21", "endpoint", 0.1) /
                               1280.0 / 1280.0;
  EXPECT_NEAR(heun->predicted_estimates[0], heun_endpoint,
              kProductTolerance * heun_endpoint);
}

TEST(SelectOde, InterpolatesLogLinearlyBetweenCalibratedScales) {
  // At eps = sqrt(0.1 * 0.01), the log-midpoint, A is the geometric mean of
  // A(0.1) and A(0.01). Backward Euler, N = 163840 / 2 = 81920: r below
  // 1/4, non-stiff.
  const double eps = std::sqrt(0.1 * 0.01);
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kSampledMax, 1.0}};
  const OdeSelection selection = Select(cards, Query(eps, targets));
  const OdeCandidate* be = Find(selection, "ode.backward_euler", 81920);
  ASSERT_NE(be, nullptr);
  ASSERT_EQ(be->regime, 0U);
  const double mean =
      std::sqrt(Constant("ode.backward_euler", "sampled_max", 0.1) *
                Constant("ode.backward_euler", "sampled_max", 0.01));
  const double expected = kSafety * mean / 163840.0;
  ASSERT_EQ(be->predicted_estimates.size(), 1U);
  EXPECT_NEAR(be->predicted_estimates[0], expected,
              kInterpolationTolerance * expected);
}

TEST(SelectOde, RegimeBounds) {
  EXPECT_EQ(SelectRegime(0.0), 0U);
  EXPECT_EQ(SelectRegime(std::nextafter(0.25, 0.0)), 0U);
  EXPECT_EQ(SelectRegime(0.25), 1U);
  EXPECT_EQ(SelectRegime(4.0), 1U);
  EXPECT_EQ(SelectRegime(std::nextafter(4.0, 5.0)), 2U);
  EXPECT_EQ(SelectRegime(std::numeric_limits<double>::infinity()), 2U);
  EXPECT_EQ(SelectRegime(std::nan("")), 2U);
}

TEST(SelectOde, UnstableCoarseStepsAreExcluded) {
  // eps = 0.01: r = 10, 5, 2.5 for N = 10, 20, 40 (not below 2), 1.25 at
  // N = 80.
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1.0}};
  const OdeSelection selection = Select(cards, Query(0.01, targets));
  for (const std::string_view card :
       {"ode.forward_euler", "ode.heun_euler_21"}) {
    for (const std::uint64_t n : {10U, 20U, 40U}) {
      const OdeCandidate* c = Find(selection, card, n);
      ASSERT_NE(c, nullptr);
      EXPECT_EQ(c->exclusion, SelectExclusion::kUnstable) << card << " " << n;
    }
    EXPECT_EQ(Find(selection, card, 80)->exclusion, SelectExclusion::kNone);
  }
  // Backward Euler is unconditionally stable; stiff at N = 10 (r = 10).
  const OdeCandidate* be = Find(selection, "ode.backward_euler", 10);
  ASSERT_NE(be, nullptr);
  EXPECT_EQ(be->regime, 2U);
  EXPECT_EQ(be->exclusion, SelectExclusion::kNone);
}

TEST(SelectOde, AnEstimatorThatDoesNotApplyIsExcluded) {
  std::vector<MethodCard> cards = OdeCards();
  for (MethodCard& card : cards) {
    for (CardEstimator& estimator : card.estimators) {
      for (CardPredicate& condition : estimator.applicability) {
        if (condition.quantity == PredicateQuantity::kSteps) {
          condition.value = 100.0;  // steps ge 100
        }
      }
    }
  }
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1.0}};
  const OdeSelection selection = Select(cards, Query(1.0, targets));
  for (const std::uint64_t n : {10U, 20U, 40U, 80U}) {
    EXPECT_EQ(Find(selection, "ode.backward_euler", n)->exclusion,
              SelectExclusion::kNotApplicable);
  }
  EXPECT_EQ(Find(selection, "ode.backward_euler", 160)->exclusion,
            SelectExclusion::kNone);
  ASSERT_FALSE(selection.candidates.empty());
  const OdeCandidate& chosen = Chosen(selection);
  EXPECT_GE(chosen.coarse_steps, 100U);
}

TEST(SelectOde, OutsideTheCalibrationThereIsNoPrediction) {
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1.0}};
  const auto all_outside = [&](const OdeSelectQuery& query) {
    const OdeSelection selection = Select(cards, query);
    EXPECT_EQ(selection.candidates.size(), 3 * (OdeRuleLadder().k_max + 1));
    for (const OdeCandidate& candidate : selection.candidates) {
      if (candidate.exclusion != SelectExclusion::kUnstable) {
        EXPECT_EQ(candidate.exclusion, SelectExclusion::kOutsideCalibration)
            << candidate.card << " " << candidate.coarse_steps;
        EXPECT_TRUE(candidate.predicted_estimates.empty());
      }
    }
    EXPECT_FALSE(selection.chosen.has_value());
  };
  OdeSelectQuery query = Query(1.0, targets);
  query.start = 0.5;
  query.end = 1.5;
  all_outside(query);
  query = Query(1.0, targets);
  query.initial_value = 1.0;
  all_outside(query);
  query = Query(1.0, targets);
  query.end = 2.0;
  all_outside(query);
  all_outside(Query(std::nextafter(0.001, 0.0), targets));
  all_outside(Query(std::nextafter(1.0, 2.0), targets));
  // The ends of the calibrated range are predicted.
  EXPECT_TRUE(Select(cards, Query(0.001, targets)).chosen.has_value());
  EXPECT_TRUE(Select(cards, Query(1.0, targets)).chosen.has_value());

  // A card the rule does not know, or of another order.
  std::vector<MethodCard> other = OdeCards();
  other[0].id = "ode.other";
  other[1].order = 3;
  const OdeSelection selection = Select(other, Query(1.0, targets));
  for (const OdeCandidate& candidate : selection.candidates) {
    if (candidate.card_index < 2) {
      EXPECT_EQ(candidate.exclusion, SelectExclusion::kOutsideCalibration);
    }
  }

  // A regime with no calibrated factor: forward Euler made unconditionally
  // stable is stiff at eps = 0.01, N = 10 (r = 10).
  std::vector<MethodCard> stable = OdeCards();
  MethodCard& fe = stable[1];
  ASSERT_EQ(fe.id, "ode.forward_euler");
  fe.max_step_over_scale.reset();
  fe.estimators[0].applicability.erase(fe.estimators[0].applicability.begin());
  const OdeSelection stiff = Select(stable, Query(0.01, targets));
  const OdeCandidate* c = Find(stiff, "ode.forward_euler", 10);
  ASSERT_NE(c, nullptr);
  EXPECT_EQ(c->regime, 2U);
  EXPECT_EQ(c->exclusion, SelectExclusion::kOutsideCalibration);
}

TEST(SelectOde, ChoosesTheLeastPredictedWork) {
  // eps = 1, endpoint within 1e-3, all non-stiff (r <= 1/10):
  // forward Euler needs 2.198 A / (2N) <= 1e-3 with A = 0.0709875..., so
  // N >= 78.02: N = 80, work 3 * 80 = 240; Heun-Euler needs
  // 2.198 A / (2N)^2 <= 1e-3 with A = 0.0385924..., so 2N >= 9.21: N = 10,
  // work 2 * 3 * 10 = 60; backward Euler, as forward Euler, N = 80,
  // work 4 * 3 * 80 = 960.
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeSelection selection = Select(cards, Query(1.0, targets));
  ASSERT_TRUE(selection.chosen.has_value());
  const OdeCandidate& chosen = Chosen(selection);
  EXPECT_EQ(chosen.card, "ode.heun_euler_21");
  EXPECT_EQ(chosen.coarse_steps, 10U);
  EXPECT_EQ(chosen.weighted_work, 60.0);
  EXPECT_EQ(Find(selection, "ode.forward_euler", 40)->exclusion,
            SelectExclusion::kPredictedMiss);
  EXPECT_EQ(Find(selection, "ode.forward_euler", 80)->exclusion,
            SelectExclusion::kNone);
  EXPECT_EQ(Find(selection, "ode.forward_euler", 80)->weighted_work, 240.0);
  EXPECT_EQ(Find(selection, "ode.backward_euler", 40)->exclusion,
            SelectExclusion::kPredictedMiss);
  EXPECT_EQ(Find(selection, "ode.backward_euler", 80)->weighted_work, 960.0);
  // Every candidate predicted to meet the target has at least that work.
  for (const OdeCandidate& candidate : selection.candidates) {
    if (candidate.exclusion == SelectExclusion::kNone) {
      EXPECT_GE(candidate.weighted_work, chosen.weighted_work);
    }
  }
}

TEST(SelectOde, TiesGoToTheFirstCardThenTheFewestSteps) {
  // Two copies of forward Euler that charge nothing per step: every
  // candidate has weighted work 0, so every candidate predicted to meet the
  // target ties. At eps = 1, endpoint within 1e-3, those are N >= 80 (see
  // ChoosesTheLeastPredictedWork), 11 per card: the first card's N = 80 wins.
  std::vector<MethodCard> cards;
  const std::vector<MethodCard> ode = OdeCards();
  MethodCard free_card = Card(ode, "ode.forward_euler");
  free_card.work_per_step = {};
  cards.push_back(free_card);
  cards.push_back(free_card);
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeSelection selection = Select(cards, Query(1.0, targets));
  int tied = 0;
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_EQ(candidate.weighted_work, 0.0);
    if (candidate.exclusion == SelectExclusion::kNone) {
      ++tied;
      EXPECT_GE(candidate.coarse_steps, 80U);
    }
  }
  EXPECT_EQ(tied, 22);
  ASSERT_TRUE(selection.chosen.has_value());
  EXPECT_EQ(Chosen(selection).card_index, 0U);
  EXPECT_EQ(Chosen(selection).coarse_steps, 80U);
}

TEST(SelectOde, NoCandidatePredictedToMeetTheTargetsMeansNoChoice) {
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget targets[] = {{SelectQoi::kSampledMax, 1e-30}};
  const OdeSelection selection = Select(cards, Query(0.1, targets));
  EXPECT_FALSE(selection.chosen.has_value());
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_NE(candidate.exclusion, SelectExclusion::kNone);
  }
  const OdeSelection none = Select({}, Query(0.1, targets));
  EXPECT_TRUE(none.candidates.empty());
  EXPECT_FALSE(none.chosen.has_value());
}

TEST(SelectOde, TheFilterIsRecordedAndFilteredCardsGetNoCandidate) {
  std::vector<MethodCard> cards = OdeCards();
  cards[0].models = {"other"};
  cards[2].devices = {"cuda"};
  const SelectTarget targets[] = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeSelection selection = Select(cards, Query(1.0, targets));
  ASSERT_EQ(selection.filter.size(), 3U);
  EXPECT_EQ(selection.filter[0].reason, CardFilterReason::kModel);
  EXPECT_EQ(selection.filter[1].reason, CardFilterReason::kAdmitted);
  EXPECT_EQ(selection.filter[2].reason, CardFilterReason::kDevice);
  ASSERT_EQ(selection.candidates.size(), OdeRuleLadder().k_max + 1);
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_EQ(candidate.card_index, 1U);
  }
}

TEST(SelectOde, PredictedWorkOfEachCard) {
  const std::vector<MethodCard> cards = OdeCards();
  const Result<OdeWorkCounts> fe =
      PredictOdeWork(Card(cards, "ode.forward_euler"), 7);
  ASSERT_TRUE(fe.ok());
  EXPECT_EQ(fe->steps, 7U);
  EXPECT_EQ(fe->rhs_evaluations, 7U);
  EXPECT_EQ(fe->jacobian_evaluations, 0U);
  EXPECT_EQ(fe->nonlinear_solves, 0U);
  EXPECT_EQ(fe->newton_iterations, 0U);
  EXPECT_EQ(fe->linear_solves, 0U);
  const Result<OdeWorkCounts> heun =
      PredictOdeWork(Card(cards, "ode.heun_euler_21"), 7);
  ASSERT_TRUE(heun.ok());
  EXPECT_EQ(heun->rhs_evaluations, 14U);
  EXPECT_EQ(heun->jacobian_evaluations, 0U);
  const Result<OdeWorkCounts> be =
      PredictOdeWork(Card(cards, "ode.backward_euler"), 7);
  ASSERT_TRUE(be.ok());
  EXPECT_EQ(be->rhs_evaluations, 14U);
  EXPECT_EQ(be->jacobian_evaluations, 7U);
  EXPECT_EQ(be->nonlinear_solves, 7U);
  EXPECT_EQ(be->newton_iterations, 7U);
  EXPECT_EQ(be->linear_solves, 7U);
  EXPECT_EQ(WeightedWork(*be, {1.0, 1.0, 1.0}), 28.0);
  EXPECT_EQ(WeightedWork(*be, {1.0, 0.0, 0.5}), 17.5);

  // Overflow at 2^63 steps of two right-hand sides, not at 2^62.
  const std::uint64_t half = std::uint64_t{1} << 63U;
  EXPECT_EQ(
      PredictOdeWork(Card(cards, "ode.heun_euler_21"), half).status().code(),
      ErrorCode::kOverflow);
  EXPECT_TRUE(PredictOdeWork(Card(cards, "ode.heun_euler_21"), half / 2).ok());
  MethodCard huge = Card(cards, "ode.backward_euler");
  huge.work_per_step.rhs_evaluations =
      std::numeric_limits<std::uint64_t>::max();
  EXPECT_EQ(PredictOdeWork(huge, 1).status().code(), ErrorCode::kOverflow);
}

TEST(SelectOde, RefusesInvalidQueries) {
  const std::vector<MethodCard> cards = OdeCards();
  const SelectTarget good[] = {{SelectQoi::kEndpoint, 1e-3}};
  const double nan = std::nan("");
  const double inf = std::numeric_limits<double>::infinity();
  std::vector<OdeSelectQuery> bad;
  OdeSelectQuery q = Query(1.0, good);
  q.model = "";
  bad.push_back(q);
  for (const double eps : {0.0, -1.0, nan, inf}) {
    bad.push_back(Query(eps, good));
  }
  for (const double t : {nan, inf}) {
    q = Query(1.0, good);
    q.start = t;
    bad.push_back(q);
    q = Query(1.0, good);
    q.end = t;
    bad.push_back(q);
    q = Query(1.0, good);
    q.initial_value = t;
    bad.push_back(q);
  }
  q = Query(1.0, good);
  q.end = 0.0;
  bad.push_back(q);
  q = Query(1.0, good);
  q.start = -std::numeric_limits<double>::max();
  q.end = std::numeric_limits<double>::max();
  bad.push_back(q);
  q = Query(1.0, good);
  q.devices = {};
  bad.push_back(q);
  q = Query(1.0, {});
  bad.push_back(q);
  const SelectTarget zero[] = {{SelectQoi::kEndpoint, 0.0}};
  const SelectTarget not_finite[] = {{SelectQoi::kEndpoint, inf}};
  const SelectTarget twice[] = {{SelectQoi::kEndpoint, 1e-3},
                                {SelectQoi::kEndpoint, 1e-2}};
  const SelectTarget unknown[] = {{OutOfRange<SelectQoi>(7), 1e-3}};
  for (const std::span<const SelectTarget> targets :
       {std::span<const SelectTarget>(zero),
        std::span<const SelectTarget>(not_finite),
        std::span<const SelectTarget>(twice),
        std::span<const SelectTarget>(unknown)}) {
    bad.push_back(Query(1.0, targets));
  }
  for (std::size_t i = 0; i < bad.size(); ++i) {
    EXPECT_EQ(SelectOde(cards, bad[i]).status().code(),
              ErrorCode::kInvalidArgument)
        << i;
  }
  EXPECT_TRUE(SelectQoiName(OutOfRange<SelectQoi>(7)).empty());
  EXPECT_EQ(SelectQoiName(SelectQoi::kSampledMax), "sampled_max");
}

}  // namespace
}  // namespace imce
