// SPDX-License-Identifier: Apache-2.0
// engine.assess against the valid run record fixtures of contract 0.1.0
// (contracts/fixtures/0.1.0/valid/run_record, CTX-CONTRACTS). From each
// fixture the inputs of a verdict are read: the mode, the budget and the
// measured cost; the state from the selection and the attempts; the
// tolerance of each quantity of interest from the problem and its evidence
// (class, applicability, number) from the assessment. Assess() must give
// the outcome, reason code and `met` of each quantity of interest that the
// fixture records, so the expected values are the contract's.
#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "assess_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"

namespace imce {
namespace {

using internal_engine_assess_test::Element;
using internal_engine_assess_test::Has;
using internal_engine_assess_test::Member;
using internal_engine_assess_test::Number;
using internal_engine_assess_test::ReadJson;
using internal_engine_assess_test::Repository;
using internal_engine_assess_test::Text;

RunState StateOf(const Json& record) {
  const Json& attempts = Member(record, "attempts");
  const Json& chosen = Member(Member(record, "selection"), "chosen");
  if (attempts.size() == 0) {
    // Nothing ran: the fixtures of this case have no chosen candidate.
    EXPECT_EQ(chosen.kind(), JsonKind::kNull);
    return RunState::kInfeasible;
  }
  const std::string status =
      Text(Member(Element(attempts, attempts.size() - 1), "status"));
  if (status == "completed") {
    return RunState::kCompleted;
  }
  if (status == "stopped_by_budget") {
    return RunState::kStoppedByBudget;
  }
  if (status == "cancelled") {
    return RunState::kCancelled;
  }
  EXPECT_EQ(status, "failed");
  return RunState::kSolverFailure;
}

EvidenceClass ClassOf(const std::string& name) {
  if (name == "Prediction") {
    return EvidenceClass::kPrediction;
  }
  if (name == "Indicator") {
    return EvidenceClass::kIndicator;
  }
  if (name == "Posterior estimate") {
    return EvidenceClass::kPosteriorEstimate;
  }
  if (name == "Certified bound") {
    return EvidenceClass::kCertifiedBound;
  }
  EXPECT_EQ(name, "Reference error");
  return EvidenceClass::kReferenceError;
}

double ToleranceOf(const Json& problem, const std::string& qoi) {
  const Json& qois = Member(problem, "qois");
  for (std::size_t i = 0; i < qois.size(); ++i) {
    if (Text(Member(Element(qois, i), "id")) == qoi) {
      return Number(Member(Element(qois, i), "tolerance"));
    }
  }
  ADD_FAILURE() << "no QoI " << qoi << " in the problem";
  return 0.0;
}

void CheckFixture(const std::filesystem::path& path) {
  const Json record = ReadJson(path);
  const Json& problem = Member(record, "problem");
  const Json& budget = Member(problem, "budget");
  const Json& measured = Member(Member(record, "cost"), "measured");
  const Json& assessment = Member(record, "assessment");
  const Json& assessed = Member(assessment, "qois");

  AssessmentInput input;
  input.mode = Text(Member(problem, "mode")) == "benchmark"
                   ? RequestMode::kBenchmark
                   : RequestMode::kNormal;
  input.state = StateOf(record);
  input.budget.wall_time_seconds = Number(Member(budget, "wall_time_seconds"));
  input.budget.memory_bytes = *Member(budget, "memory_bytes").AsUint64();
  input.measured.wall_time_seconds =
      Number(Member(measured, "wall_time_seconds"));
  input.measured.peak_memory_bytes =
      *Member(measured, "peak_memory_bytes").AsUint64();

  std::vector<QoiEvidence> evidence;
  std::vector<std::optional<bool>> expected_met;
  for (std::size_t i = 0; i < assessed.size(); ++i) {
    const Json& q = Element(assessed, i);
    const std::string id = Text(Member(q, "qoi"));
    QoiEvidence e;
    e.tolerance = ToleranceOf(problem, id);
    EXPECT_EQ(e.tolerance, Number(Member(q, "tolerance"))) << id;
    e.evidence_class = ClassOf(Text(Member(q, "evidence_class")));
    e.applicable = *Member(q, "applicable").AsBool();
    if (Member(q, "estimate").kind() != JsonKind::kNull) {
      e.estimate = Number(Member(q, "estimate"));
    }
    evidence.push_back(e);
    const Json& met = Member(q, "met");
    expected_met.push_back(met.kind() == JsonKind::kNull
                               ? std::nullopt
                               : std::optional<bool>(*met.AsBool()));
  }
  input.qois = evidence;

  std::vector<QoiVerdict> qois(evidence.size());
  Verdict verdict;
  const Status status = Assess(input, qois, verdict);
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_EQ(OutcomeName(verdict.outcome), Text(Member(assessment, "outcome")));
  EXPECT_EQ(FailureReasonName(verdict.reason),
            Has(assessment, "reason_code")
                ? Text(Member(assessment, "reason_code"))
                : std::string());
  for (std::size_t i = 0; i < qois.size(); ++i) {
    EXPECT_EQ(qois[i].met, expected_met[i]) << "QoI " << i;
  }
}

TEST(AssessFixtures, VerdictsAreThoseOfTheContractFixtures) {
  const std::filesystem::path directory =
      Repository("contracts/fixtures/0.1.0/valid/run_record");
  std::set<std::filesystem::path> files;
  std::error_code error;
  for (const auto& entry :
       std::filesystem::directory_iterator(directory, error)) {
    if (entry.path().extension() == ".json") {
      files.insert(entry.path());
    }
  }
  ASSERT_FALSE(error) << error.message();
  // The seven fixtures of contract 0.1.0: every outcome but a failure other
  // than a cancellation, and target_met both on an estimate and, in
  // benchmark mode, on a reference error.
  ASSERT_EQ(files.size(), 7U);
  std::set<std::string> outcomes;
  for (const std::filesystem::path& file : files) {
    SCOPED_TRACE(file.filename().string());
    CheckFixture(file);
    outcomes.insert(
        Text(Member(Member(ReadJson(file), "assessment"), "outcome")));
  }
  EXPECT_EQ(outcomes, (std::set<std::string>{
                          "assessment_unavailable", "budget_exceeded", "failed",
                          "infeasible", "target_met", "target_missed"}));
}

}  // namespace
}  // namespace imce
