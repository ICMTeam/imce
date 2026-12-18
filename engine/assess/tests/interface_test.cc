// SPDX-License-Identifier: Apache-2.0
// research/interfaces/assess.json against engine.assess and the run record
// contract 0.1.0: the file lists exactly the outcomes Assess() can return
// (AssessOutcomes(), each reached by an input below, and no other value of
// Outcome has a name), and its outcomes, failure reason codes and evidence
// classes are the enumerations of contracts/schemas/0.1.0/
// run_record.schema.json, in the same order, under the names the code
// writes.
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assess_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/foundation/io/json.h"

namespace imce {
namespace {

using internal_engine_assess_test::Member;
using internal_engine_assess_test::OutOfRange;
using internal_engine_assess_test::ReadJson;
using internal_engine_assess_test::Repository;
using internal_engine_assess_test::Strings;
using internal_engine_assess_test::Text;

constexpr std::string_view kInterface = "research/interfaces/assess.json";
constexpr std::string_view kSchema =
    "contracts/schemas/0.1.0/run_record.schema.json";

std::vector<std::string> SchemaEnum(const Json& schema, const char* def) {
  return Strings(Member(Member(Member(schema, "$defs"), def), "enum"));
}

std::vector<std::string> OutcomeNames() {
  std::vector<std::string> names;
  for (const Outcome outcome : AssessOutcomes()) {
    names.emplace_back(OutcomeName(outcome));
  }
  return names;
}

// An input that reaches each outcome.
Outcome Witness(Outcome outcome) {
  const QoiEvidence met[] = {
      {1e-3, EvidenceClass::kPosteriorEstimate, true, 1e-4}};
  const QoiEvidence missed[] = {
      {1e-3, EvidenceClass::kPosteriorEstimate, true, 1e-2}};
  const QoiEvidence unavailable[] = {
      {1e-3, EvidenceClass::kPosteriorEstimate, false, std::nullopt}};
  AssessmentInput input;
  input.budget = {10.0, 1U << 28U};
  input.measured = {0.002, 1U << 22U};
  input.qois = met;
  switch (outcome) {
    case Outcome::kTargetMet:
      break;
    case Outcome::kTargetMissed:
      input.qois = missed;
      break;
    case Outcome::kBudgetExceeded:
      input.state = RunState::kStoppedByBudget;
      break;
    case Outcome::kInfeasible:
      input.state = RunState::kInfeasible;
      break;
    case Outcome::kAssessmentUnavailable:
      input.qois = unavailable;
      break;
    case Outcome::kFailed:
      input.state = RunState::kSolverFailure;
      break;
  }
  QoiVerdict qoi;
  Verdict verdict;
  EXPECT_TRUE(Assess(input, std::span<QoiVerdict>(&qoi, 1), verdict).ok());
  return verdict.outcome;
}

TEST(AssessInterface, ListsTheOutcomesAssessReturns) {
  const Json file = ReadJson(Repository(kInterface));
  EXPECT_EQ(Text(Member(file, "module")), "engine.assess");
  EXPECT_EQ(Strings(Member(file, "outcomes")), OutcomeNames());
  const std::span<const Outcome> outcomes = AssessOutcomes();
  EXPECT_EQ(outcomes.size(), 6U);
  EXPECT_EQ(std::set<Outcome>(outcomes.begin(), outcomes.end()).size(),
            outcomes.size());
  for (const Outcome outcome : outcomes) {
    SCOPED_TRACE(std::string(OutcomeName(outcome)));
    EXPECT_FALSE(OutcomeName(outcome).empty());
    EXPECT_EQ(Witness(outcome), outcome);
  }
  // Outcome has no other named value: the enumeration has six.
  for (int value = 6; value < 256; ++value) {
    EXPECT_TRUE(OutcomeName(OutOfRange<Outcome>(value)).empty()) << value;
  }
}

TEST(AssessInterface, EnumerationsAreTheContracts) {
  const Json file = ReadJson(Repository(kInterface));
  const Json schema = ReadJson(Repository(kSchema));
  EXPECT_EQ(Text(Member(file, "contract_version")), "0.1.0");
  EXPECT_EQ(Strings(Member(file, "outcomes")), SchemaEnum(schema, "outcome"));

  std::vector<std::string> reasons;
  for (const FailureReason reason :
       {FailureReason::kCancelled, FailureReason::kInvalidRequest,
        FailureReason::kSolverFailure, FailureReason::kInternalError}) {
    reasons.emplace_back(FailureReasonName(reason));
  }
  EXPECT_EQ(Strings(Member(file, "failed_reason_codes")), reasons);
  EXPECT_EQ(reasons, SchemaEnum(schema, "reason_code"));

  std::vector<std::string> classes;
  for (const EvidenceClass evidence_class :
       {EvidenceClass::kPrediction, EvidenceClass::kIndicator,
        EvidenceClass::kPosteriorEstimate, EvidenceClass::kCertifiedBound,
        EvidenceClass::kReferenceError}) {
    classes.emplace_back(EvidenceClassName(evidence_class));
  }
  EXPECT_EQ(Strings(Member(file, "evidence_classes")), classes);
  EXPECT_EQ(classes, SchemaEnum(schema, "evidence_class"));
}

}  // namespace
}  // namespace imce
