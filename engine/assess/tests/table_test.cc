// SPDX-License-Identifier: Apache-2.0
// engine.assess against a table of cases written from the specification:
// docs/mathematics/error-and-cost.md sections 1 and 2 and the run record
// contract 0.1.0 (R8: a prediction or an indicator never establishes a
// target; E1: no number when the applicability predicate fails; R9: no
// reference error in normal mode). Every outcome appears, the precedence
// of the outcomes is exercised, and the distinction "the estimate exceeds
// the tolerance" versus "the true error exceeds the tolerance" is checked
// with the same numbers under each evidence class. Each expected value is
// written by hand from the specification, not computed by the code.
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "assess_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

using internal_engine_assess_test::OutOfRange;

constexpr AssessBudget kBudget{10.0, 1U << 28U};
constexpr AssessMeasuredCost kWithin{0.002, 1U << 22U};

constexpr EvidenceClass kPe = EvidenceClass::kPosteriorEstimate;
constexpr EvidenceClass kCb = EvidenceClass::kCertifiedBound;
constexpr EvidenceClass kRe = EvidenceClass::kReferenceError;
constexpr EvidenceClass kPr = EvidenceClass::kPrediction;
constexpr EvidenceClass kIn = EvidenceClass::kIndicator;

QoiEvidence Number(EvidenceClass c, double estimate, double tolerance) {
  return QoiEvidence{tolerance, c, true, estimate};
}

QoiEvidence NotApplicable(EvidenceClass c, double tolerance) {
  return QoiEvidence{tolerance, c, false, std::nullopt};
}

struct Expected {
  QoiFinding finding;
  std::optional<bool> met;
};

struct Row {
  std::string name;
  RequestMode mode;
  RunState state;
  AssessMeasuredCost measured;
  std::vector<QoiEvidence> qois;
  Outcome outcome;
  FailureReason reason;
  std::vector<Expected> expected;
};

std::vector<Row> MetRows() {
  const RequestMode n = RequestMode::kNormal;
  const RequestMode b = RequestMode::kBenchmark;
  const RunState done = RunState::kCompleted;
  return {
      // target_met: each evidence class that can establish a target.
      {"met by estimate",
       n,
       done,
       kWithin,
       {Number(kPe, 3.4e-6, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}}},
      {"met by bound",
       n,
       done,
       kWithin,
       {Number(kCb, 5e-4, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByBound, true}}},
      {"met by reference (benchmark)",
       b,
       done,
       kWithin,
       {Number(kRe, 1.7e-4, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByReference, true}}},
      {"estimate equal to tolerance meets it",
       n,
       done,
       kWithin,
       {Number(kPe, 1e-3, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}}},
      {"estimate zero meets it",
       n,
       done,
       kWithin,
       {Number(kPe, 0.0, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}}},
      {"two QoIs met",
       n,
       done,
       kWithin,
       {Number(kPe, 1e-4, 1e-3), Number(kCb, 1e-3, 1e-2)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}, {QoiFinding::kMetByBound, true}}},
  };
}

std::vector<Row> MissedRows() {
  const RequestMode n = RequestMode::kNormal;
  const RequestMode b = RequestMode::kBenchmark;
  const RunState done = RunState::kCompleted;
  return {
      // target_missed: the estimate exceeds the tolerance, which is not the
      // true error exceeding it; only a reference error shows that.
      {"estimate exceeds tolerance",
       n,
       done,
       kWithin,
       {Number(kPe, 7.1e-5, 1e-5)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kEstimateExceeds, false}}},
      {"bound exceeds tolerance",
       n,
       done,
       kWithin,
       {Number(kCb, 7.1e-5, 1e-5)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kBoundExceeds, false}}},
      {"true error exceeds tolerance (benchmark)",
       b,
       done,
       kWithin,
       {Number(kRe, 7.1e-5, 1e-5)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kErrorExceeds, false}}},
      {"estimate just above tolerance",
       n,
       done,
       kWithin,
       {Number(kPe, std::nextafter(1e-3, 1.0), 1e-3)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kEstimateExceeds, false}}},
      {"one met, one missed",
       n,
       done,
       kWithin,
       {Number(kPe, 1e-4, 1e-3), Number(kPe, 2e-2, 1e-2)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true},
        {QoiFinding::kEstimateExceeds, false}}},
      {"missed wins over unavailable",
       n,
       done,
       kWithin,
       {NotApplicable(kPe, 1e-3), Number(kPe, 2e-2, 1e-2)},
       Outcome::kTargetMissed,
       FailureReason::kNone,
       {{QoiFinding::kNotApplicable, std::nullopt},
        {QoiFinding::kEstimateExceeds, false}}},
  };
}

std::vector<Row> UnavailableRows() {
  const RequestMode n = RequestMode::kNormal;
  const RunState done = RunState::kCompleted;
  return {
      // assessment_unavailable: no number (E1), or evidence that never
      // establishes a target (R8), whatever its number.
      {"applicability fails",
       n,
       done,
       kWithin,
       {NotApplicable(kPe, 1e-3), NotApplicable(kPe, 1e-2)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kNotApplicable, std::nullopt},
        {QoiFinding::kNotApplicable, std::nullopt}}},
      {"indicator within tolerance",
       n,
       done,
       kWithin,
       {Number(kIn, 1e-6, 1e-3)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kCannotEstablish, std::nullopt}}},
      {"indicator above tolerance",
       n,
       done,
       kWithin,
       {Number(kIn, 1.0, 1e-3)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kCannotEstablish, std::nullopt}}},
      {"prediction within tolerance",
       n,
       done,
       kWithin,
       {Number(kPr, 1e-6, 1e-3)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kCannotEstablish, std::nullopt}}},
      {"prediction not applicable",
       n,
       done,
       kWithin,
       {NotApplicable(kPr, 1e-3)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kCannotEstablish, std::nullopt}}},
      {"met and unavailable",
       n,
       done,
       kWithin,
       {Number(kPe, 1e-4, 1e-3), NotApplicable(kCb, 1e-3)},
       Outcome::kAssessmentUnavailable,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true},
        {QoiFinding::kNotApplicable, std::nullopt}}},
  };
}

std::vector<Row> BudgetRows() {
  const RequestMode n = RequestMode::kNormal;
  const RunState done = RunState::kCompleted;
  const Expected not_assessed{QoiFinding::kNotAssessed, std::nullopt};
  return {
      // budget_exceeded: an attempt stopped by the budget, or a completed
      // run whose whole-request cost exceeds it (R10); it wins over the
      // targets, which are still judged.
      {"stopped by budget",
       n,
       RunState::kStoppedByBudget,
       kWithin,
       {Number(kPe, 1e-4, 1e-3)},
       Outcome::kBudgetExceeded,
       FailureReason::kNone,
       {not_assessed}},
      {"stopped by budget, no QoI",
       n,
       RunState::kStoppedByBudget,
       kWithin,
       {},
       Outcome::kBudgetExceeded,
       FailureReason::kNone,
       {}},
      {"completed over wall time",
       n,
       done,
       {10.5, 1U << 22U},
       {Number(kPe, 1e-4, 1e-3)},
       Outcome::kBudgetExceeded,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}}},
      {"completed over memory",
       n,
       done,
       {0.002, (1U << 28U) + 1U},
       {Number(kPe, 1e-2, 1e-3)},
       Outcome::kBudgetExceeded,
       FailureReason::kNone,
       {{QoiFinding::kEstimateExceeds, false}}},
      {"completed at the budget",
       n,
       done,
       {10.0, 1U << 28U},
       {Number(kPe, 1e-4, 1e-3)},
       Outcome::kTargetMet,
       FailureReason::kNone,
       {{QoiFinding::kMetByEstimate, true}}},
  };
}

std::vector<Row> StopRows() {
  const RequestMode n = RequestMode::kNormal;
  const RequestMode b = RequestMode::kBenchmark;
  const Expected not_assessed{QoiFinding::kNotAssessed, std::nullopt};
  return {
      // infeasible: no admissible candidate, so nothing ran; it wins over a
      // measured overrun (contract fixture infeasible.json).
      {"infeasible",
       n,
       RunState::kInfeasible,
       kWithin,
       {Number(kPe, 1e-4, 1e-3)},
       Outcome::kInfeasible,
       FailureReason::kNone,
       {not_assessed}},
      {"infeasible over memory",
       n,
       RunState::kInfeasible,
       {0.002, 1U << 29U},
       {},
       Outcome::kInfeasible,
       FailureReason::kNone,
       {}},
      // failed with each reason code; a cancellation is failed/cancelled.
      {"cancelled",
       n,
       RunState::kCancelled,
       kWithin,
       {Number(kPe, 1e-4, 1e-3)},
       Outcome::kFailed,
       FailureReason::kCancelled,
       {not_assessed}},
      {"cancelled over wall time",
       n,
       RunState::kCancelled,
       {11.0, 1U << 22U},
       {},
       Outcome::kFailed,
       FailureReason::kCancelled,
       {}},
      {"invalid request",
       n,
       RunState::kInvalidRequest,
       kWithin,
       {},
       Outcome::kFailed,
       FailureReason::kInvalidRequest,
       {}},
      {"solver failure",
       b,
       RunState::kSolverFailure,
       kWithin,
       {Number(kRe, 1e-4, 1e-3)},
       Outcome::kFailed,
       FailureReason::kSolverFailure,
       {not_assessed}},
      {"internal error",
       n,
       RunState::kInternalError,
       kWithin,
       {},
       Outcome::kFailed,
       FailureReason::kInternalError,
       {}},
  };
}

std::vector<Row> Table() {
  std::vector<Row> rows;
  for (std::vector<Row> (*part)() :
       {MetRows, MissedRows, UnavailableRows, BudgetRows, StopRows}) {
    std::vector<Row> more = part();
    rows.insert(rows.end(), more.begin(), more.end());
  }
  return rows;
}

TEST(AssessTable, EveryRowGivesItsSpecifiedVerdict) {
  std::set<Outcome> seen;
  for (const Row& row : Table()) {
    SCOPED_TRACE(row.name);
    ASSERT_EQ(row.qois.size(), row.expected.size());
    AssessmentInput input;
    input.mode = row.mode;
    input.state = row.state;
    input.budget = kBudget;
    input.measured = row.measured;
    input.qois = row.qois;
    std::vector<QoiVerdict> qois(row.qois.size());
    Verdict verdict;
    ASSERT_TRUE(Assess(input, qois, verdict).ok());
    EXPECT_EQ(verdict.outcome, row.outcome);
    EXPECT_EQ(verdict.reason, row.reason);
    for (std::size_t i = 0; i < qois.size(); ++i) {
      SCOPED_TRACE(i);
      EXPECT_EQ(qois[i].finding, row.expected[i].finding);
      EXPECT_EQ(qois[i].met, row.expected[i].met);
    }
    seen.insert(verdict.outcome);
  }
  const std::set<Outcome> all{Outcome::kTargetMet,
                              Outcome::kTargetMissed,
                              Outcome::kBudgetExceeded,
                              Outcome::kInfeasible,
                              Outcome::kAssessmentUnavailable,
                              Outcome::kFailed};
  EXPECT_EQ(seen, all);
}

// The same error number and tolerance under each evidence class: only a
// reference error says that the true error exceeds the tolerance, and only
// the classes of error-and-cost.md section 1 may judge the target.
TEST(AssessTable, EstimateExceedsIsNotTrueErrorExceeds) {
  struct Case {
    EvidenceClass evidence_class;
    RequestMode mode;
    QoiFinding finding;
    std::optional<bool> met;
    Outcome outcome;
  };
  const Case cases[] = {
      {kPe, RequestMode::kNormal, QoiFinding::kEstimateExceeds, false,
       Outcome::kTargetMissed},
      {kCb, RequestMode::kNormal, QoiFinding::kBoundExceeds, false,
       Outcome::kTargetMissed},
      {kRe, RequestMode::kBenchmark, QoiFinding::kErrorExceeds, false,
       Outcome::kTargetMissed},
      {kIn, RequestMode::kNormal, QoiFinding::kCannotEstablish, std::nullopt,
       Outcome::kAssessmentUnavailable},
      {kPr, RequestMode::kNormal, QoiFinding::kCannotEstablish, std::nullopt,
       Outcome::kAssessmentUnavailable},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(std::string(EvidenceClassName(c.evidence_class)));
    const QoiEvidence evidence[] = {Number(c.evidence_class, 2e-3, 1e-3)};
    AssessmentInput input;
    input.mode = c.mode;
    input.budget = kBudget;
    input.measured = kWithin;
    input.qois = evidence;
    QoiVerdict qoi;
    Verdict verdict;
    ASSERT_TRUE(Assess(input, std::span<QoiVerdict>(&qoi, 1), verdict).ok());
    EXPECT_EQ(qoi.finding, c.finding);
    EXPECT_EQ(qoi.met, c.met);
    EXPECT_EQ(verdict.outcome, c.outcome);
  }
}

// A pure function: the same arguments give the same verdict, the input is
// not changed, and the verdict does not depend on earlier calls.
TEST(AssessTable, VerdictIsAFunctionOfItsArguments) {
  const QoiEvidence a[] = {Number(kPe, 2e-3, 1e-3)};
  const QoiEvidence b[] = {Number(kPe, 1e-4, 1e-3)};
  AssessmentInput input;
  input.budget = kBudget;
  input.measured = kWithin;
  for (int round = 0; round < 3; ++round) {
    for (const auto* evidence : {&a, &b}) {
      input.qois = *evidence;
      QoiVerdict qoi;
      Verdict verdict;
      ASSERT_TRUE(Assess(input, std::span<QoiVerdict>(&qoi, 1), verdict).ok());
      const bool missed = evidence == &a;
      EXPECT_EQ(verdict.outcome,
                missed ? Outcome::kTargetMissed : Outcome::kTargetMet);
      EXPECT_EQ(qoi.met, !missed);
      EXPECT_EQ((*evidence)[0].estimate, missed ? 2e-3 : 1e-4);
    }
  }
}

// Invalid input is refused with kInvalidArgument and leaves every output
// as it was.
TEST(AssessTable, RefusesInvalidInputWithoutChangingOutputs) {
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  struct Case {
    std::string name;
    RequestMode mode;
    RunState state;
    AssessBudget budget;
    AssessMeasuredCost measured;
    std::vector<QoiEvidence> qois;
    std::size_t outputs;
  };
  const RequestMode n = RequestMode::kNormal;
  const RunState done = RunState::kCompleted;
  const QoiEvidence ok = Number(kPe, 1e-4, 1e-3);
  const std::vector<Case> cases = {
      {"reference error in normal mode",
       n,
       done,
       kBudget,
       kWithin,
       {Number(kRe, 1e-4, 1e-3)},
       1},
      {"reference error not applicable in normal mode",
       n,
       done,
       kBudget,
       kWithin,
       {NotApplicable(kRe, 1e-3)},
       1},
      {"completed without QoI", n, done, kBudget, kWithin, {}, 0},
      {"output size differs", n, done, kBudget, kWithin, {ok}, 2},
      {"zero tolerance", n, done, kBudget, kWithin, {Number(kPe, 0, 0)}, 1},
      {"negative tolerance",
       n,
       done,
       kBudget,
       kWithin,
       {Number(kPe, 0, -1e-3)},
       1},
      {"infinite tolerance",
       n,
       done,
       kBudget,
       kWithin,
       {Number(kPe, 0, inf)},
       1},
      {"NaN tolerance", n, done, kBudget, kWithin, {Number(kPe, 0, nan)}, 1},
      {"negative estimate",
       n,
       done,
       kBudget,
       kWithin,
       {Number(kPe, -1e-9, 1e-3)},
       1},
      {"NaN estimate", n, done, kBudget, kWithin, {Number(kPe, nan, 1e-3)}, 1},
      {"infinite estimate",
       n,
       done,
       kBudget,
       kWithin,
       {Number(kPe, inf, 1e-3)},
       1},
      {"applicable without estimate",
       n,
       done,
       kBudget,
       kWithin,
       {QoiEvidence{1e-3, kPe, true, std::nullopt}},
       1},
      {"estimate when not applicable",
       n,
       done,
       kBudget,
       kWithin,
       {QoiEvidence{1e-3, kPe, false, 1e-4}},
       1},
      {"evidence class out of range",
       n,
       done,
       kBudget,
       kWithin,
       {QoiEvidence{1e-3, OutOfRange<EvidenceClass>(5), true, 1e-4}},
       1},
      {"invalid QoI of a failed run",
       n,
       RunState::kSolverFailure,
       kBudget,
       kWithin,
       {Number(kPe, nan, 1e-3)},
       1},
      {"mode out of range",
       OutOfRange<RequestMode>(2),
       done,
       kBudget,
       kWithin,
       {ok},
       1},
      {"state out of range",
       n,
       OutOfRange<RunState>(7),
       kBudget,
       kWithin,
       {ok},
       1},
      {"zero wall-time budget", n, done, {0.0, 1}, kWithin, {ok}, 1},
      {"NaN wall-time budget", n, done, {nan, 1}, kWithin, {ok}, 1},
      {"infinite wall-time budget", n, done, {inf, 1}, kWithin, {ok}, 1},
      {"zero memory budget", n, done, {10.0, 0}, kWithin, {ok}, 1},
      {"negative measured time", n, done, kBudget, {-1.0, 0}, {ok}, 1},
      {"NaN measured time", n, done, kBudget, {nan, 0}, {ok}, 1},
      {"infinite measured time", n, done, kBudget, {inf, 0}, {ok}, 1},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    AssessmentInput input;
    input.mode = c.mode;
    input.state = c.state;
    input.budget = c.budget;
    input.measured = c.measured;
    input.qois = c.qois;
    const QoiVerdict sentinel{QoiFinding::kMetByBound, true};
    std::vector<QoiVerdict> qois(c.outputs, sentinel);
    Verdict verdict{Outcome::kInfeasible, FailureReason::kSolverFailure};
    const Status status = Assess(input, qois, verdict);
    EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(verdict.outcome, Outcome::kInfeasible);
    EXPECT_EQ(verdict.reason, FailureReason::kSolverFailure);
    for (const QoiVerdict& q : qois) {
      EXPECT_EQ(q.finding, sentinel.finding);
      EXPECT_EQ(q.met, sentinel.met);
    }
  }
}

TEST(AssessTable, NamesAreTheContractNames) {
  EXPECT_EQ(OutcomeName(Outcome::kTargetMet), "target_met");
  EXPECT_EQ(OutcomeName(Outcome::kTargetMissed), "target_missed");
  EXPECT_EQ(OutcomeName(Outcome::kBudgetExceeded), "budget_exceeded");
  EXPECT_EQ(OutcomeName(Outcome::kInfeasible), "infeasible");
  EXPECT_EQ(OutcomeName(Outcome::kAssessmentUnavailable),
            "assessment_unavailable");
  EXPECT_EQ(OutcomeName(Outcome::kFailed), "failed");
  EXPECT_EQ(OutcomeName(OutOfRange<Outcome>(6)), "");
  EXPECT_EQ(FailureReasonName(FailureReason::kNone), "");
  EXPECT_EQ(FailureReasonName(FailureReason::kCancelled), "cancelled");
  EXPECT_EQ(FailureReasonName(FailureReason::kInvalidRequest),
            "invalid_request");
  EXPECT_EQ(FailureReasonName(FailureReason::kSolverFailure), "solver_failure");
  EXPECT_EQ(FailureReasonName(FailureReason::kInternalError), "internal_error");
  EXPECT_EQ(FailureReasonName(OutOfRange<FailureReason>(5)), "");
  EXPECT_EQ(EvidenceClassName(kPr), "Prediction");
  EXPECT_EQ(EvidenceClassName(kIn), "Indicator");
  EXPECT_EQ(EvidenceClassName(kPe), "Posterior estimate");
  EXPECT_EQ(EvidenceClassName(kCb), "Certified bound");
  EXPECT_EQ(EvidenceClassName(kRe), "Reference error");
  EXPECT_EQ(EvidenceClassName(OutOfRange<EvidenceClass>(5)), "");
}

}  // namespace
}  // namespace imce
