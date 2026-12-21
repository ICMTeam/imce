// SPDX-License-Identifier: Apache-2.0
// Export writes versioned rows including failed and rejected runs
// (acceptance A2).
//
// Export.EveryOutcome runs requests written here with RunOde() of
// engine.run (a run met at the first attempt with two targets, a retrying
// run, an infeasible one, runs cancelled before and during the first
// attempt, a run stopped by the budget, one over a memory budget of one
// byte, one that misses its target, and two refused requests), stores their
// records as text, reads them back and exports them together. It checks
// the header against the columns of the specification (record.h), and
// that the rows are, in order, one per attempt and target (one per target
// for a record without attempts), each with rows_version and
// record_version 0.1.0, and with every field equal to what the test writes
// from the OdeRunResult and the request themselves: names written here,
// numbers by their bits after reading the field back with strtod, the
// weighted work of each attempt computed here from its solves and the
// weights of ode_rule.json. It checks that the rows include failed
// (cancelled), infeasible, budget-exceeded, missed and refused requests.
// Export.Refusals checks that a record of another version or format is
// refused, and that no record gives the header alone.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "record_test_util.h"

namespace imce {
namespace {

using internal_engine_record_test::Bits;
using internal_engine_record_test::Canceller;
using internal_engine_record_test::Case;
using internal_engine_record_test::Drive;
using internal_engine_record_test::FrozenWeights;
using internal_engine_record_test::ObservationSet;
using internal_engine_record_test::OdeCards;
using internal_engine_record_test::RetryTolerance;
using internal_engine_record_test::TestProvenance;
using internal_engine_record_test::TickingClock;
using internal_engine_record_test::ValueEnd;
using internal_engine_record_test::ValueText;
using internal_engine_record_test::Weighted;
using internal_engine_record_test::Without;
using internal_engine_record_test::WithValue;
using internal_engine_record_test::WorkClock;

constexpr Nanoseconds kTick{1000000};  // 1 ms per reading
constexpr Nanoseconds kPerStep{1000};  // 1 us per accepted step

// The columns of the specification (record.h), written here.
const std::vector<std::string>& Header() {
  static const std::vector<std::string> header = {"rows_version",
                                                  "record_version",
                                                  "record",
                                                  "attempt",
                                                  "card",
                                                  "coarse_steps",
                                                  "target",
                                                  "qoi",
                                                  "tolerance",
                                                  "predicted_estimate",
                                                  "estimate",
                                                  "met",
                                                  "predicted_weighted_work",
                                                  "weighted_work",
                                                  "attempt_time_ns",
                                                  "wall_time_ns",
                                                  "state",
                                                  "outcome",
                                                  "reason",
                                                  "refusal"};
  return header;
}

// Names written here (error-and-cost.md and record.h).
std::string StateName(RunState state) {
  switch (state) {
    case RunState::kCompleted:
      return "completed";
    case RunState::kInfeasible:
      return "infeasible";
    case RunState::kStoppedByBudget:
      return "stopped_by_budget";
    case RunState::kCancelled:
      return "cancelled";
    case RunState::kInvalidRequest:
      return "invalid_request";
    case RunState::kSolverFailure:
      return "solver_failure";
    case RunState::kInternalError:
      return "internal_error";
  }
  return "?";
}

std::string OutcomeText(Outcome outcome) {
  switch (outcome) {
    case Outcome::kTargetMet:
      return "target_met";
    case Outcome::kTargetMissed:
      return "target_missed";
    case Outcome::kBudgetExceeded:
      return "budget_exceeded";
    case Outcome::kInfeasible:
      return "infeasible";
    case Outcome::kAssessmentUnavailable:
      return "assessment_unavailable";
    case Outcome::kFailed:
      return "failed";
  }
  return "?";
}

std::string ReasonText(FailureReason reason) {
  switch (reason) {
    case FailureReason::kNone:
      return "none";
    case FailureReason::kCancelled:
      return "cancelled";
    case FailureReason::kInvalidRequest:
      return "invalid_request";
    case FailureReason::kSolverFailure:
      return "solver_failure";
    case FailureReason::kInternalError:
      return "internal_error";
  }
  return "?";
}

std::vector<std::string> Split(const std::string& line) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream in(line);
  while (std::getline(in, field, ',')) {
    fields.push_back(field);
  }
  if (!line.empty() && line.back() == ',') {
    fields.emplace_back();
  }
  return fields;
}

// A number field, read back with strtod.
std::uint64_t NumberBits(const std::string& field) {
  EXPECT_FALSE(field.empty());
  char* end = nullptr;
  const double value = std::strtod(field.c_str(), &end);
  EXPECT_EQ(end, field.c_str() + field.size()) << field;
  return Bits(value);
}

struct Stored {
  Case c;
  Result<OdeRunResult> result = Status(ErrorCode::kInternal, "not run");
  std::string text;
};

Stored RunAndStore(const std::vector<MethodCard>& cards, Case c, Drive drive,
                   std::optional<std::uint64_t> cancel_at = std::nullopt) {
  TickingClock ticking(kTick);
  WorkClock work(kPerStep);
  Canceller canceller;
  canceller.at = cancel_at;
  RunControl control;
  control.cancellation = &canceller.cancellation;
  control.sink = {&Canceller::Notify, &canceller};
  if (drive == Drive::kTicking) {
    control.clock = &ticking;
  } else if (drive == Drive::kWork) {
    control.clock = &work.clock;
    control.step_observer = {&WorkClock::Notify, &work};
  }
  Stored stored;
  stored.c = std::move(c);
  const OdeRunRequest request = stored.c.Request();
  stored.result = RunOde(cards, request, control);
  const Result<Json> record =
      stored.result.ok()
          ? MakeRunRecord(stored.c.name, TestProvenance(), cards, request,
                          *stored.result)
          : MakeRefusedRecord(stored.c.name, TestProvenance(), cards, request,
                              stored.result.status());
  EXPECT_TRUE(record.ok()) << stored.c.name;
  if (record.ok()) {
    const Result<std::string> text = WriteRunRecord(*record);
    EXPECT_TRUE(text.ok());
    stored.text = text.ok() ? *text : std::string();
  }
  return stored;
}

Case MakeCase(std::string name, std::vector<SelectTarget> targets) {
  Case c;
  c.name = std::move(name);
  c.times = ObservationSet();
  c.targets = std::move(targets);
  return c;
}

std::vector<Stored> StoredRuns(const std::vector<MethodCard>& cards) {
  const double endpoint = RetryTolerance(cards, SelectQoi::kEndpoint);
  const SelectTarget retry = {SelectQoi::kEndpoint, endpoint};
  std::vector<Stored> made;
  made.push_back(RunAndStore(cards,
                             MakeCase("met", {{SelectQoi::kEndpoint, 1e-3},
                                              {SelectQoi::kSampledMax, 1e-2}}),
                             Drive::kSteady));
  made.push_back(
      RunAndStore(cards, MakeCase("retry", {retry}), Drive::kTicking));
  made.push_back(RunAndStore(
      cards, MakeCase("infeasible", {{SelectQoi::kEndpoint, 1e-300}}),
      Drive::kSteady));
  made.push_back(RunAndStore(cards, MakeCase("cancel.start", {retry}),
                             Drive::kTicking, 0));
  made.push_back(RunAndStore(cards, MakeCase("cancel.attempt", {retry}),
                             Drive::kTicking, 3));
  Case stopped = MakeCase("budget.stopped", {retry});
  stopped.budget_seconds = 5e-6;
  made.push_back(RunAndStore(cards, std::move(stopped), Drive::kWork));
  Case missed = MakeCase("budget.missed", {retry});
  missed.budget_seconds = 89e-6;
  made.push_back(RunAndStore(cards, std::move(missed), Drive::kWork));
  Case memory = MakeCase("memory", {retry});
  memory.memory_bytes = 1;
  made.push_back(RunAndStore(cards, std::move(memory), Drive::kSteady));
  Case refused = MakeCase("refused.budget", {retry});
  refused.budget_seconds = -1.0;
  made.push_back(RunAndStore(cards, std::move(refused), Drive::kSteady));
  Case no_target = MakeCase("refused.targets", {});
  made.push_back(RunAndStore(cards, std::move(no_target), Drive::kSteady));
  return made;
}

// The rows the test expects of a stored run, written from its request and
// result.
std::vector<std::vector<std::string>> ExpectedRows(const Stored& s) {
  std::vector<std::vector<std::string>> rows;
  const std::size_t targets = s.c.targets.size();
  const std::size_t attempts = s.result.ok() ? s.result->attempts.size() : 0;
  for (std::size_t a = 0; a < (attempts > 0 ? attempts : 1); ++a) {
    for (std::size_t t = 0; t < (targets > 0 ? targets : 1); ++t) {
      std::vector<std::string> row(Header().size());
      row[0] = "0.1.0";
      row[1] = "0.1.0";
      row[2] = s.c.name;
      if (t < targets) {
        row[6] = std::to_string(t);
        row[7] = s.c.targets[t].qoi == SelectQoi::kEndpoint ? "endpoint"
                                                            : "sampled_max";
        row[8] = "<number>";  // compared by its bits below
      }
      if (!s.result.ok()) {
        const bool invalid =
            s.result.status().code() == ErrorCode::kInvalidArgument;
        row[16] = invalid ? "invalid_request" : "internal_error";
        row[17] = "failed";
        row[18] = invalid ? "invalid_request" : "internal_error";
        row[19] = std::string(ErrorCodeName(s.result.status().code()));
        rows.push_back(std::move(row));
        continue;
      }
      const OdeRunResult& r = *s.result;
      row[15] = std::to_string(r.charges.wall_time.count());
      row[16] = StateName(r.state);
      row[17] = OutcomeText(r.verdict.outcome);
      row[18] = ReasonText(r.verdict.reason);
      if (attempts > 0 && r.selection.has_value()) {
        const OdeAttempt& at = r.attempts[a];
        const OdeCandidate& cand = r.selection->candidates[at.candidate];
        row[3] = std::to_string(a);
        row[4] = at.card;
        row[5] = std::to_string(at.coarse_steps);
        if (t < cand.predicted_estimates.size()) {
          row[9] = "<number>";
        }
        if (t < at.estimates.size() &&
            at.estimates[t].assessment.estimate().has_value()) {
          row[10] = "<number>";
        }
        const std::optional<bool> met = r.qoi_verdicts[t].met;
        if (a + 1 == attempts && met.has_value()) {
          row[11] = *met ? "true" : "false";
        }
        row[12] = "<number>";
        row[13] = "<number>";
        row[14] = std::to_string(at.time.count());
      }
      rows.push_back(std::move(row));
    }
  }
  return rows;
}

// The numbers of a row, by their bits, written from the request and result.
void ExpectNumbers(const Stored& s, std::size_t a, std::size_t t,
                   const std::vector<std::string>& got, const WorkWeights& w) {
  if (t < s.c.targets.size()) {
    EXPECT_EQ(NumberBits(got[8]), Bits(s.c.targets[t].tolerance));
  }
  if (!s.result.ok() || s.result->attempts.empty() ||
      !s.result->selection.has_value()) {
    return;
  }
  const OdeAttempt& at = s.result->attempts[a];
  const OdeCandidate& cand = s.result->selection->candidates[at.candidate];
  if (t < cand.predicted_estimates.size()) {
    EXPECT_EQ(NumberBits(got[9]), Bits(cand.predicted_estimates[t]));
  }
  const std::optional<double> estimate =
      t < at.estimates.size() ? at.estimates[t].assessment.estimate()
                              : std::nullopt;
  if (estimate.has_value()) {
    EXPECT_EQ(NumberBits(got[10]), Bits(*estimate));
  }
  EXPECT_EQ(NumberBits(got[12]), Bits(cand.weighted_work));
  double weighted = 0.0;
  for (const std::optional<OdeWorkCounts>* work :
       {&at.coarse_work, &at.fine_work}) {
    if (work->has_value()) {
      weighted += Weighted(**work, w);
    }
  }
  EXPECT_EQ(NumberBits(got[13]), Bits(weighted));
}

TEST(Export, EveryOutcome) {
  const std::vector<MethodCard> cards = OdeCards();
  ASSERT_FALSE(cards.empty());
  const WorkWeights weights = FrozenWeights();
  const std::vector<Stored> runs = StoredRuns(cards);
  std::vector<Json> records;
  for (const Stored& s : runs) {
    ASSERT_FALSE(s.text.empty()) << s.c.name;
    // The refused fixtures are refused by RunOde(), the others are run.
    EXPECT_EQ(s.result.ok(), s.c.name.rfind("refused.", 0) != 0) << s.c.name;
    Result<Json> read = ReadRunRecord(s.text);
    ASSERT_TRUE(read.ok()) << s.c.name;
    records.push_back(std::move(read).value());
  }
  const Result<std::string> csv = ExportCalibrationRows(records);
  ASSERT_TRUE(csv.ok()) << csv.status().message();
  EXPECT_EQ(csv->find('"'), std::string::npos);
  ASSERT_FALSE(csv->empty());
  EXPECT_EQ(csv->back(), '\n');
  std::istringstream lines(*csv);
  std::string line;
  ASSERT_TRUE(std::getline(lines, line));
  EXPECT_EQ(Split(line), Header());
  std::set<std::string> outcomes;
  std::size_t rows_seen = 0;
  for (const Stored& s : runs) {
    SCOPED_TRACE(s.c.name);
    const std::size_t attempts = s.result.ok() ? s.result->attempts.size() : 0;
    const std::size_t targets = s.c.targets.size();
    const std::vector<std::vector<std::string>> expected = ExpectedRows(s);
    for (std::size_t i = 0; i < expected.size(); ++i) {
      ASSERT_TRUE(std::getline(lines, line));
      ++rows_seen;
      const std::vector<std::string> got = Split(line);
      ASSERT_EQ(got.size(), Header().size()) << line;
      for (std::size_t col = 0; col < Header().size(); ++col) {
        if (expected[i][col] == "<number>") {
          continue;
        }
        EXPECT_EQ(got[col], expected[i][col]) << Header()[col] << ": " << line;
      }
      const std::size_t t = targets > 0 ? i % targets : 0;
      const std::size_t a = targets > 0 ? i / targets : i;
      ExpectNumbers(s, attempts > 0 ? a : 0, t, got, weights);
      outcomes.insert(got[17] + "/" + got[18] +
                      (got[19].empty() ? "" : "/refused"));
    }
  }
  EXPECT_FALSE(std::getline(lines, line)) << "extra row: " << line;
  EXPECT_GE(rows_seen, runs.size());
  for (const std::string kind :
       {"target_met/none", "target_missed/none", "infeasible/none",
        "budget_exceeded/none", "failed/cancelled",
        "failed/invalid_request/refused"}) {
    EXPECT_EQ(outcomes.count(kind), 1U) << kind;
  }
}

TEST(Export, Refusals) {
  const Result<std::string> empty =
      ExportCalibrationRows(std::span<const Json>());
  ASSERT_TRUE(empty.ok());
  std::string header;
  for (std::size_t i = 0; i < Header().size(); ++i) {
    header += (i > 0 ? "," : "") + Header()[i];
  }
  EXPECT_EQ(*empty, header + "\n");

  const std::vector<MethodCard> cards = OdeCards();
  const Stored s = RunAndStore(
      cards, MakeCase("met", {{SelectQoi::kEndpoint, 1e-3}}), Drive::kSteady);
  ASSERT_FALSE(s.text.empty());
  std::string other = s.text;
  // The record's own version is its last member.
  const std::size_t at = other.rfind(R"("version":"0.1.0")");
  ASSERT_NE(at, std::string::npos);
  other.replace(at, 17, R"("version":"0.2.0")");
  Result<Json> parsed = ParseJson(other);
  ASSERT_TRUE(parsed.ok());
  std::vector<Json> records;
  records.push_back(std::move(parsed).value());
  EXPECT_EQ(ExportCalibrationRows(records).status().code(),
            ErrorCode::kVersion);
  Result<Json> not_record = ParseJson(R"({"format":"x"})");
  ASSERT_TRUE(not_record.ok());
  records.clear();
  records.push_back(std::move(not_record).value());
  EXPECT_EQ(ExportCalibrationRows(records).status().code(),
            ErrorCode::kEncoding);
  // Each change alone, in a completed joint run (two targets): a member a
  // row reads missing or of the wrong kind, and per-target arrays of
  // another length than the targets.
  const Stored joint = RunAndStore(
      cards,
      MakeCase("joint",
               {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kSampledMax, 1e-2}}),
      Drive::kSteady);
  ASSERT_TRUE(joint.result.ok());
  ASSERT_EQ(joint.result->state, RunState::kCompleted);
  const std::string& text = joint.text;
  // The first element of an array member, alone.
  auto first_only = [&text](std::string_view anchor, std::string_view key) {
    const std::string array = ValueText(text, anchor, key);
    return "[" + array.substr(1, ValueEnd(array, 1) - 1) + "]";
  };
  // The `estimated` event of the first attempt (the first of its kind)
  // made a `solved` event.
  const std::string estimated = R"("kind":"estimated")";
  std::string not_estimated = text;
  const std::size_t event = not_estimated.find(estimated);
  ASSERT_NE(event, std::string::npos);
  not_estimated.replace(event, estimated.size(), R"("kind":"solved")");
  const std::string changed[] = {
      Without(text, R"("charges":)", "wall_time_ns"),
      WithValue(text, R"("attempts":[{)", "weighted_work", R"("x")"),
      WithValue(text, R"("attempts":[{)", "estimates", "[1,1]"),
      WithValue(text, R"("run":)", "qoi_verdicts",
                first_only(R"("run":)", "qoi_verdicts")),
      WithValue(text, R"("run":)", "evidence",
                first_only(R"("run":)", "evidence")),
      WithValue(text, R"("attempts":[{)", "estimates",
                first_only(R"("attempts":[{)", "estimates")),
      // The estimated attempt without estimates; estimates without an
      // `estimated` event.
      WithValue(text, R"("attempts":[{)", "estimates", "[]"),
      not_estimated,
  };
  // The predictions of each candidate that predicts both targets,
  // truncated to the first and extended by a third.
  std::vector<std::string> mutations(std::begin(changed), std::end(changed));
  const std::string key = R"("predicted_estimates":)";
  for (std::size_t at = text.find(key); at != std::string::npos;
       at = text.find(key, at + 1)) {
    const std::size_t open = at + key.size();
    const std::size_t close = ValueEnd(text, open);
    const std::string array = text.substr(open, close - open);
    const std::size_t comma = ValueEnd(array, 1);
    if (array == "[]" || array[comma] != ',') {
      continue;
    }
    mutations.push_back(text.substr(0, open) + array.substr(0, comma) + "]" +
                        text.substr(close));
    mutations.push_back(text.substr(0, open) +
                        array.substr(0, array.size() - 1) + ",1.0]" +
                        text.substr(close));
  }
  ASSERT_GT(mutations.size(), std::size(changed));
  for (const std::string& bad_text : mutations) {
    EXPECT_NE(bad_text, text);
    Result<Json> bad = ParseJson(bad_text);
    ASSERT_TRUE(bad.ok()) << bad_text.substr(0, 80);
    records.clear();
    records.push_back(std::move(bad).value());
    EXPECT_EQ(ExportCalibrationRows(records).status().code(),
              ErrorCode::kEncoding)
        << bad_text.substr(0, 80);
  }
}

}  // namespace
}  // namespace imce
