// SPDX-License-Identifier: Apache-2.0
// The method cards of catalog/methods/ode (A2): each validates against the
// method_card contract (ReadContractDocument()), and its facts are those of
// kernels.time (DescribeOdeMethod(), IsStableStep()) and of the work
// Solve() charges per step; the estimator's safety factor is the largest
// per-regime factor of CLM-ESTIMATE-EFFECTIVITY.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/records/contracts.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"
#include "ode_test_util.h"

namespace imce {
namespace {

// The largest per-regime safety factor of CLM-ESTIMATE-EFFECTIVITY
// (2.1979, stiff regime), rounded up to the card's precision.
constexpr double kSafetyFactor = 2.198;

const RecordValue& Field(const RecordValue& object, std::string_view key) {
  const Result<const RecordValue*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const RecordValue null_value;
  return found.ok() ? **found : null_value;
}

std::string TextOf(const RecordValue& object, std::string_view key) {
  const Result<std::string_view> text = Field(object, key).AsString();
  EXPECT_TRUE(text.ok()) << key;
  return text.ok() ? std::string(*text) : std::string();
}

double NumberOf(const RecordValue& object, std::string_view key) {
  const Result<double> number = Field(object, key).AsDouble();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : std::nan("");
}

std::int64_t IntegerOf(const RecordValue& object, std::string_view key) {
  const Result<std::int64_t> number = Field(object, key).AsInt64();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : -1;
}

// The work of 64 steps of `method`, charged by Solve().
constexpr std::int64_t kSteps = 64;
TimeWork WorkOfSteps(OdeMethod method) {
  RelaxationModel model;
  model.epsilon = 1.0;
  OdeStrategy strategy;
  strategy.method = method;
  strategy.steps = kSteps;
  OdeSolution solution;
  EXPECT_TRUE(Solve(model, strategy, OdeContext{}, solution).ok());
  EXPECT_EQ(solution.time_work.steps, kSteps);
  return solution.time_work;
}

TEST(MethodCards, ValidateAndStateTheFactsOfKernelsTime) {
  int cards = 0;
  for (const OdeMethod method :
       {OdeMethod::kForwardEuler, OdeMethod::kBackwardEuler,
        OdeMethod::kHeunEuler21}) {
    const OdeMethodTraits traits = DescribeOdeMethod(method);
    const std::string path =
        "catalog/methods/ode/" + std::string(traits.id) + ".json";
    const Result<std::string> text =
        ReadTextFile(ode_test::Repository(path), ode_test::kMaxBytes);
    ASSERT_TRUE(text.ok()) << path;
    std::vector<RecordViolation> violations;
    const Result<ContractDocument> card =
        ReadContractDocument(*text, &violations);
    ASSERT_TRUE(card.ok()) << path << ": " << card.status().message();
    EXPECT_TRUE(violations.empty()) << path;
    ++cards;
    EXPECT_EQ(card->kind, ContractKind::kMethodCard) << path;
    const RecordValue& value = card->value;
    EXPECT_EQ(TextOf(value, "id"), "ode." + std::string(traits.id));
    EXPECT_EQ(TextOf(value, "family"), "ode");
    EXPECT_EQ(TextOf(value, "scheme"),
              traits.is_explicit ? "explicit" : "implicit");
    EXPECT_EQ(IntegerOf(value, "order"), traits.order);
    // Stability: an explicit method is stable exactly for r < 2 (the
    // card's bound, strict), an implicit one for every r.
    const RecordValue& stability = Field(value, "stability");
    if (traits.is_explicit) {
      EXPECT_EQ(TextOf(stability, "kind"), "conditional");
      const double bound = NumberOf(stability, "max_step_over_scale");
      EXPECT_FALSE(IsStableStep(method, bound, 1.0));
      EXPECT_TRUE(IsStableStep(method, std::nextafter(bound, 0.0), 1.0));
    } else {
      EXPECT_EQ(TextOf(stability, "kind"), "unconditional");
      EXPECT_TRUE(IsStableStep(method, 1.0e6, 1.0));
    }
    // The embedded solution, if any.
    const Result<const RecordValue*> control = value.Find("step_control");
    EXPECT_EQ(control.ok() ? IntegerOf(**control, "embedded_order") : 0,
              traits.embedded_order);
    // The deterministic work of one step, as Solve() charges it, exactly:
    // N times the card's counts, plus, for the implicit stage, one
    // right-hand side and one Jacobian per Newton iteration (counted at
    // run time).
    const RecordValue& work = Field(value, "work_per_step");
    const TimeWork measured = WorkOfSteps(method);
    const std::int64_t iterations = measured.algebra.newton_iterations;
    EXPECT_EQ(iterations > 0, !traits.is_explicit) << path;
    EXPECT_EQ(measured.rhs_evaluations,
              (kSteps * IntegerOf(work, "rhs_evaluations")) + iterations)
        << path;
    EXPECT_EQ(measured.jacobian_evaluations,
              (kSteps * IntegerOf(work, "jacobian_evaluations")) + iterations)
        << path;
    EXPECT_EQ(measured.algebra.nonlinear_solves,
              kSteps * IntegerOf(work, "nonlinear_solves"))
        << path;
    // The estimator: global step doubling with the calibrated factor;
    // explicit methods apply only to a stable coarse step.
    const RecordValue& estimators = Field(value, "estimators");
    ASSERT_EQ(estimators.size(), 1U);
    const RecordValue& estimator = **estimators.At(0);
    EXPECT_EQ(TextOf(estimator, "id"), "global_step_doubling");
    EXPECT_EQ(NumberOf(estimator, "safety_factor"), kSafetyFactor);
    EXPECT_EQ(TextOf(estimator, "acts_on"), "observation_operator");
    // Applicable with two coarse steps and, for an explicit method, a
    // stable coarse step r < 2; no other condition.
    const RecordValue& applicability = Field(estimator, "applicability");
    ASSERT_EQ(applicability.size(), traits.is_explicit ? 2U : 1U) << path;
    bool stable_condition = false;
    bool two_steps = false;
    for (std::size_t i = 0; i < applicability.size(); ++i) {
      const RecordValue& condition = **applicability.At(i);
      const std::string id = TextOf(condition, "id");
      if (id == "coarse_step_stable") {
        stable_condition = true;
        EXPECT_EQ(TextOf(condition, "quantity"), "step_over_scale");
        EXPECT_EQ(TextOf(condition, "relation"), "lt");
        EXPECT_EQ(NumberOf(condition, "value"),
                  NumberOf(stability, "max_step_over_scale"));
      } else {
        EXPECT_EQ(id, "two_coarse_steps") << path;
        two_steps = true;
        EXPECT_EQ(TextOf(condition, "quantity"), "steps");
        EXPECT_EQ(TextOf(condition, "relation"), "ge");
        EXPECT_EQ(IntegerOf(condition, "value"), 2);
      }
    }
    EXPECT_TRUE(two_steps) << path;
    EXPECT_EQ(stable_condition, traits.is_explicit) << path;
  }
  EXPECT_EQ(cards, 3);
}

// The factor stated in CLM-ESTIMATE-EFFECTIVITY, read from the claim.
TEST(MethodCards, SafetyFactorIsTheClaimsLargest) {
  const Result<std::string> claim = ReadTextFile(
      ode_test::Repository("research/claims/CLM-ESTIMATE-EFFECTIVITY.yaml"),
      ode_test::kMaxBytes);
  ASSERT_TRUE(claim.ok());
  EXPECT_NE(claim->find("2.1979 (stiff"), std::string::npos);
  EXPECT_GE(kSafetyFactor, 2.1979);
  EXPECT_LT(kSafetyFactor - 2.1979, 0.001);
}

}  // namespace
}  // namespace imce
