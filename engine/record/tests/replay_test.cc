// SPDX-License-Identifier: Apache-2.0
// Replaying a record reproduces strategy, steps and verdict bit-identically
// (acceptance A1).
//
// Replay.EveryFixture runs requests written here with RunOde() of
// engine.run, on the steady clock, on a clock that ticks once per reading
// and on a clock that advances with the work (driven by a step observer
// that the replay does not have): a run that retries, one met at the first
// attempt, an infeasible one, runs cancelled at each event of a retrying
// run, runs stopped by time budgets around its solves, one over a memory
// budget of one byte, and two refused requests. For each it makes the
// record, writes it, reads the text back (the same document, the same
// text), replays it with the same cards and checks that the report finds
// every group identical and, field by field and bit by bit (doubles
// compared by their bits), that the replayed OdeRunResult equals the
// original: the selection and every candidate, the attempts with their
// solves, estimates and results, the events, the retry decision, the
// verdict with the judgement of each target, and the charges (peak memory
// excepted, which the record documents as a measurement of the process).
// It also checks that the fixtures reach every outcome they are written
// for. Replay.DetectsChanges changes one member of a stored record at a
// time and checks that the replay reports the difference in its group (and
// that peak memory alone is not one).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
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
using internal_engine_record_test::ObservationSet;
using internal_engine_record_test::OdeCards;
using internal_engine_record_test::RetryTolerance;
using internal_engine_record_test::TickingClock;
using internal_engine_record_test::WorkClock;

constexpr Nanoseconds kTick{1000000};  // 1 ms per reading
constexpr Nanoseconds kPerStep{1000};  // 1 us per accepted step

struct Fixture {
  Case c;
  Drive drive = Drive::kSteady;
  std::optional<std::uint64_t> cancel_at;
};

// A request run with RunOde(), its record and the record's text.
struct Ran {
  Result<OdeRunResult> result = Status(ErrorCode::kInternal, "not run");
  Json record;
  std::string text;
};

Ran RunAndRecord(const std::vector<MethodCard>& cards, const Fixture& f) {
  TickingClock ticking(kTick);
  WorkClock work(kPerStep);
  Canceller canceller;
  canceller.at = f.cancel_at;
  RunControl control;
  control.cancellation = &canceller.cancellation;
  control.sink = {&Canceller::Notify, &canceller};
  if (f.drive == Drive::kTicking) {
    control.clock = &ticking;
  } else if (f.drive == Drive::kWork) {
    control.clock = &work.clock;
    control.step_observer = {&WorkClock::Notify, &work};
  }
  const OdeRunRequest request = f.c.Request();
  Ran ran;
  ran.result = RunOde(cards, request, control);
  Result<Json> record =
      ran.result.ok()
          ? MakeRunRecord(f.c.name, cards, request, *ran.result)
          : MakeRefusedRecord(f.c.name, cards, request, ran.result.status());
  EXPECT_TRUE(record.ok()) << f.c.name << ": " << record.status().message();
  if (!record.ok()) {
    return ran;
  }
  ran.record = std::move(record).value();
  const Result<std::string> text = WriteRunRecord(ran.record);
  EXPECT_TRUE(text.ok()) << f.c.name;
  ran.text = text.ok() ? *text : std::string();
  return ran;
}

void ExpectSameEvents(const std::vector<RunEvent>& a,
                      const std::vector<RunEvent>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].sequence, b[i].sequence) << i;
    EXPECT_EQ(a[i].kind, b[i].kind) << i;
    EXPECT_EQ(a[i].attempt, b[i].attempt) << i;
    EXPECT_EQ(a[i].elapsed, b[i].elapsed) << i;
    EXPECT_EQ(a[i].steps, b[i].steps) << i;
    EXPECT_EQ(a[i].state, b[i].state) << i;
    EXPECT_EQ(a[i].outcome, b[i].outcome) << i;
    EXPECT_EQ(a[i].reason, b[i].reason) << i;
  }
}

void ExpectSameDoubles(const std::vector<double>& a,
                       const std::vector<double>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(Bits(a[i]), Bits(b[i])) << i;
  }
}

void ExpectSameOptional(const std::optional<double>& a,
                        const std::optional<double>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    EXPECT_EQ(Bits(*a), Bits(*b));
  }
}

void ExpectSameCounts(const std::optional<OdeWorkCounts>& a,
                      const std::optional<OdeWorkCounts>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    EXPECT_EQ(a->steps, b->steps);
    EXPECT_EQ(a->rhs_evaluations, b->rhs_evaluations);
    EXPECT_EQ(a->jacobian_evaluations, b->jacobian_evaluations);
    EXPECT_EQ(a->nonlinear_solves, b->nonlinear_solves);
    EXPECT_EQ(a->newton_iterations, b->newton_iterations);
    EXPECT_EQ(a->linear_solves, b->linear_solves);
  }
}

// The strategy: the selection with every candidate, and the retry.
void ExpectSameStrategy(const OdeRunResult& a, const OdeRunResult& b) {
  ASSERT_EQ(a.selection.has_value(), b.selection.has_value());
  if (a.selection.has_value() && b.selection.has_value()) {
    EXPECT_EQ(a.selection->chosen, b.selection->chosen);
    ASSERT_EQ(a.selection->candidates.size(), b.selection->candidates.size());
    for (std::size_t i = 0; i < a.selection->candidates.size(); ++i) {
      const OdeCandidate& x = a.selection->candidates[i];
      const OdeCandidate& y = b.selection->candidates[i];
      EXPECT_EQ(x.card, y.card);
      EXPECT_EQ(x.coarse_steps, y.coarse_steps);
      EXPECT_EQ(x.estimator, y.estimator);
      EXPECT_EQ(x.exclusion, y.exclusion);
      EXPECT_EQ(Bits(x.weighted_work), Bits(y.weighted_work));
      EXPECT_EQ(Bits(x.step_over_scale), Bits(y.step_over_scale));
      ExpectSameDoubles(x.predicted_estimates, y.predicted_estimates);
    }
  }
  EXPECT_EQ(a.retry, b.retry);
  EXPECT_EQ(a.retry_predicted_time, b.retry_predicted_time);
}

// The steps: the events and every attempt with its solves.
void ExpectSameSteps(const OdeRunResult& a, const OdeRunResult& b) {
  ExpectSameEvents(a.events, b.events);
  ASSERT_EQ(a.attempts.size(), b.attempts.size());
  for (std::size_t i = 0; i < a.attempts.size(); ++i) {
    const OdeAttempt& x = a.attempts[i];
    const OdeAttempt& y = b.attempts[i];
    EXPECT_EQ(x.candidate, y.candidate);
    EXPECT_EQ(x.card, y.card);
    EXPECT_EQ(x.coarse_steps, y.coarse_steps);
    ExpectSameCounts(x.coarse_work, y.coarse_work);
    ExpectSameCounts(x.fine_work, y.fine_work);
    EXPECT_EQ(x.time_work.steps, y.time_work.steps);
    EXPECT_EQ(x.time_work.rhs_evaluations, y.time_work.rhs_evaluations);
    EXPECT_EQ(x.observe_work.values_read, y.observe_work.values_read);
    EXPECT_EQ(x.estimate_work.observations, y.estimate_work.observations);
    EXPECT_EQ(x.solve_status.code(), y.solve_status.code());
    ExpectSameOptional(x.endpoint, y.endpoint);
    ExpectSameDoubles(x.samples, y.samples);
    EXPECT_EQ(x.time, y.time);
    ASSERT_EQ(x.estimates.size(), y.estimates.size());
    for (std::size_t t = 0; t < x.estimates.size(); ++t) {
      EXPECT_EQ(x.estimates[t].assessment.reason(),
                y.estimates[t].assessment.reason());
      ExpectSameOptional(x.estimates[t].assessment.estimate(),
                         y.estimates[t].assessment.estimate());
    }
  }
}

void ExpectSameVerdict(const OdeRunResult& a, const OdeRunResult& b) {
  EXPECT_EQ(a.state, b.state);
  EXPECT_EQ(a.verdict.outcome, b.verdict.outcome);
  EXPECT_EQ(a.verdict.reason, b.verdict.reason);
  ASSERT_EQ(a.first_verdict.has_value(), b.first_verdict.has_value());
  if (a.first_verdict.has_value() && b.first_verdict.has_value()) {
    EXPECT_EQ(a.first_verdict->outcome, b.first_verdict->outcome);
    EXPECT_EQ(a.first_verdict->reason, b.first_verdict->reason);
  }
  ASSERT_EQ(a.evidence.size(), b.evidence.size());
  for (std::size_t t = 0; t < a.evidence.size(); ++t) {
    EXPECT_EQ(Bits(a.evidence[t].tolerance), Bits(b.evidence[t].tolerance));
    EXPECT_EQ(a.evidence[t].evidence_class, b.evidence[t].evidence_class);
    EXPECT_EQ(a.evidence[t].applicable, b.evidence[t].applicable);
    ExpectSameOptional(a.evidence[t].estimate, b.evidence[t].estimate);
  }
  ASSERT_EQ(a.qoi_verdicts.size(), b.qoi_verdicts.size());
  for (std::size_t t = 0; t < a.qoi_verdicts.size(); ++t) {
    EXPECT_EQ(a.qoi_verdicts[t].finding, b.qoi_verdicts[t].finding);
    EXPECT_EQ(a.qoi_verdicts[t].met, b.qoi_verdicts[t].met);
  }
}

void ExpectSameCost(const RunCharges& a, const RunCharges& b) {
  for (std::size_t p = 0; p < kRunPhases; ++p) {
    EXPECT_EQ(a.phase_time[p], b.phase_time[p]) << p;
  }
  EXPECT_EQ(a.wall_time, b.wall_time);
  EXPECT_EQ(Bits(a.weighted_work), Bits(b.weighted_work));
  ExpectSameCounts(a.solve_work, b.solve_work);
  EXPECT_EQ(a.estimate_work.assessments, b.estimate_work.assessments);
}

// The fixtures, each with what it is written to reach.
std::vector<Fixture> Fixtures(const std::vector<MethodCard>& cards) {
  const double endpoint = RetryTolerance(cards, SelectQoi::kEndpoint);
  const double sampled = RetryTolerance(cards, SelectQoi::kSampledMax);
  const std::vector<double> times = ObservationSet();
  std::vector<Fixture> made;
  auto add = [&](std::string name, std::vector<SelectTarget> targets,
                 Drive drive) -> Fixture& {
    Fixture f;
    f.c.name = std::move(name);
    f.c.times = times;
    f.c.targets = std::move(targets);
    f.drive = drive;
    made.push_back(std::move(f));
    return made.back();
  };
  add("retry.endpoint.ticking", {{SelectQoi::kEndpoint, endpoint}},
      Drive::kTicking);
  add("retry.endpoint.steady", {{SelectQoi::kEndpoint, endpoint}},
      Drive::kSteady);
  add("retry.sampled.steady", {{SelectQoi::kSampledMax, sampled}},
      Drive::kSteady);
  // The joint request of engine.run's charges test, met without retry.
  add("met.joint.steady",
      {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kSampledMax, 1e-2}},
      Drive::kSteady);
  add("infeasible", {{SelectQoi::kEndpoint, 1e-300}}, Drive::kSteady);
  for (std::uint64_t k = 0; k < 12; ++k) {
    add("cancel.ticking." + std::to_string(k),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kTicking)
        .cancel_at = k;
  }
  for (const std::uint64_t k : {std::uint64_t{0}, std::uint64_t{3}}) {
    add("cancel.steady." + std::to_string(k),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
        .cancel_at = k;
  }
  // Budgets around the solves of the retrying run on the work clock: the
  // first solve takes 10 us, the second 20 us, the retry's 20 and 40 us.
  for (const double us : {5.0, 10.0, 25.0, 30.0, 60.0, 89.0, 90.0, 200.0}) {
    add("budget.work." + std::to_string(static_cast<int>(us)),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kWork)
        .c.budget_seconds = us * 1e-6;
  }
  // Budgets of 5.5, 10 and 13 ticks on the ticking clock (engine.run's
  // charges test): no retry; a retry stopped at its attempt_started; a
  // retry that runs.
  for (const double ticks : {5.5, 10.0, 13.0}) {
    add("budget.ticking." + std::to_string(ticks),
        {{SelectQoi::kEndpoint, endpoint}}, Drive::kTicking)
        .c.budget_seconds = ticks * 1e-3;
  }
  add("memory.one_byte", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.memory_bytes = 1;
  add("refused.budget", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.budget_seconds = 0.0;
  add("refused.devices", {{SelectQoi::kEndpoint, endpoint}}, Drive::kSteady)
      .c.devices.clear();
  return made;
}

// What the fixture reached: the outcome's name, or `refused`.
std::string Reached(const Ran& ran) {
  if (!ran.result.ok()) {
    return "refused";
  }
  std::string reached(OutcomeName(ran.result->verdict.outcome));
  if (ran.result->state == RunState::kStoppedByBudget) {
    reached += "/stopped";
  }
  if (ran.result->attempts.size() == 2) {
    reached += "/retried";
  }
  return reached;
}

TEST(Replay, EveryFixture) {
  const std::vector<MethodCard> cards = OdeCards();
  ASSERT_FALSE(cards.empty());
  std::set<std::string> reached;
  std::size_t refused = 0;
  for (const Fixture& f : Fixtures(cards)) {
    SCOPED_TRACE(f.c.name);
    const Ran ran = RunAndRecord(cards, f);
    ASSERT_FALSE(ran.text.empty());
    reached.insert(Reached(ran));
    refused += ran.result.ok() ? 0 : 1;
    // Persistence: the text reads back as the same document and text.
    const Result<Json> read = ReadRunRecord(ran.text);
    ASSERT_TRUE(read.ok()) << read.status().message();
    EXPECT_TRUE(read->Equals(ran.record));
    const Result<std::string> again = WriteRunRecord(*read);
    ASSERT_TRUE(again.ok());
    EXPECT_EQ(*again, ran.text);
    // Replay of the stored text.
    const Result<ReplayReport> report = ReplayRunRecord(cards, *read);
    ASSERT_TRUE(report.ok()) << report.status().message();
    EXPECT_TRUE(report->strategy_identical);
    EXPECT_TRUE(report->steps_identical);
    EXPECT_TRUE(report->verdict_identical);
    EXPECT_TRUE(report->cost_identical);
    EXPECT_TRUE(report->differences.empty()) << report->differences.front();
    ASSERT_EQ(report->result.has_value(), ran.result.ok());
    if (!ran.result.ok()) {
      // A refusal is replayed as the same refusal.
      const Result<OdeRunResult> direct =
          RunOde(cards, f.c.Request(), RunControl{});
      ASSERT_FALSE(direct.ok());
      EXPECT_EQ(direct.status().code(), ran.result.status().code());
      continue;
    }
    if (!report->result.has_value()) {
      continue;  // reported by the ASSERT_EQ above
    }
    const OdeRunResult& replayed = *report->result;
    ExpectSameStrategy(*ran.result, replayed);
    ExpectSameSteps(*ran.result, replayed);
    ExpectSameVerdict(*ran.result, replayed);
    ExpectSameCost(ran.result->charges, replayed.charges);
  }
  // The fixtures reach what they are written for.
  EXPECT_EQ(refused, 2U);
  for (const std::string expected :
       {"target_met", "target_met/retried", "target_missed", "infeasible",
        "failed", "budget_exceeded", "budget_exceeded/stopped",
        "budget_exceeded/stopped/retried"}) {
    EXPECT_TRUE(reached.count(expected) == 1) << expected;
  }
}

// Replaces the first occurrence of `from` after `anchor` in `text`.
std::string Changed(std::string text, std::string_view anchor,
                    std::string_view from, std::string_view to) {
  const std::size_t at = text.find(anchor);
  EXPECT_NE(at, std::string::npos) << anchor;
  const std::size_t where = text.find(from, at);
  EXPECT_NE(where, std::string::npos) << from;
  if (where != std::string::npos) {
    text.replace(where, from.size(), to);
  }
  return text;
}

TEST(Replay, DetectsChanges) {
  const std::vector<MethodCard> cards = OdeCards();
  Fixture f;
  f.c.name = "retry.endpoint.ticking";
  f.c.times = ObservationSet();
  f.c.targets = {
      {SelectQoi::kEndpoint, RetryTolerance(cards, SelectQoi::kEndpoint)}};
  f.drive = Drive::kTicking;
  const Ran ran = RunAndRecord(cards, f);
  ASSERT_TRUE(ran.result.ok());
  ASSERT_EQ(ran.result->attempts.size(), 2U);
  ASSERT_EQ(ran.result->verdict.outcome, Outcome::kTargetMet);
  const std::string n_text =
      std::to_string(ran.result->attempts[1].coarse_steps);
  struct Change {
    std::string what;
    std::string text;
    bool strategy, steps, verdict, cost;
  };
  const Change changes[] = {
      {"the verdict",
       Changed(ran.text, R"("first_verdict":)", R"("outcome":"target_met")",
               R"("outcome":"target_missed")"),
       true, true, false, true},
      {"the retry decision",
       Changed(ran.text, R"("retry":)", R"("scheduled")", R"("no_candidate")"),
       false, true, true, true},
      {"the steps of the retry",
       Changed(ran.text, R"("kind":"retry_scheduled")", R"("steps":)" + n_text,
               R"("steps":)" + n_text + "1"),
       true, false, true, true},
      // The time of an event: the replay's clock returns it, so the
      // replayed event has it too, and the time charged to the phases no
      // longer agrees with the stored charges.
      {"the time of an event",
       Changed(ran.text, R"("events":[)", R"("elapsed_ns":1000000,)",
               R"("elapsed_ns":1000001,)"),
       true, true, true, false},
      {"the charged work",
       Changed(ran.text, R"("charges":)", R"("weighted_work":)",
               R"("weighted_work":1)"),
       true, true, true, false},
      // Peak memory is not compared.
      {"peak memory",
       Changed(ran.text, R"("peak_memory_bytes":)", R"("peak_memory_bytes":)",
               R"("peak_memory_bytes":1)"),
       true, true, true, true},
  };
  for (const Change& change : changes) {
    ASSERT_NE(change.text, ran.text);
    const Result<Json> read = ReadRunRecord(change.text);
    ASSERT_TRUE(read.ok()) << read.status().message();
    const Result<ReplayReport> report = ReplayRunRecord(cards, *read);
    ASSERT_TRUE(report.ok()) << report.status().message();
    EXPECT_EQ(report->strategy_identical, change.strategy) << change.what;
    EXPECT_EQ(report->steps_identical, change.steps) << change.what;
    EXPECT_EQ(report->verdict_identical, change.verdict) << change.what;
    EXPECT_EQ(report->cost_identical, change.cost) << change.what;
    EXPECT_EQ(report->identical(),
              change.strategy && change.steps && change.verdict && change.cost);
  }
}

TEST(Replay, Refusals) {
  const std::vector<MethodCard> cards = OdeCards();
  Fixture f;
  f.c.name = "met";
  f.c.targets = {{SelectQoi::kEndpoint, 1e-3}};
  const Ran ran = RunAndRecord(cards, f);
  ASSERT_TRUE(ran.result.ok());
  // Other cards than the record's.
  const std::span<const MethodCard> fewer(cards.data(), cards.size() - 1);
  EXPECT_EQ(ReplayRunRecord(fewer, ran.record).status().code(),
            ErrorCode::kInvalidArgument);
  // Another version, another format, a missing member, a bad id.
  EXPECT_EQ(ReadRunRecord(Changed(ran.text, R"("version":)", "0.1.0", "0.2.0"))
                .status()
                .code(),
            ErrorCode::kVersion);
  EXPECT_EQ(ReadRunRecord(
                Changed(ran.text, R"("format":)", "imce.engine", "imce.other"))
                .status()
                .code(),
            ErrorCode::kEncoding);
  EXPECT_EQ(ReadRunRecord(
                Changed(ran.text, R"("run":)", R"("retry":)", R"("retries":)"))
                .status()
                .code(),
            ErrorCode::kEncoding);
  EXPECT_EQ(ReadRunRecord("{").status().code(), ErrorCode::kEncoding);
  const OdeRunRequest request = f.c.Request();
  EXPECT_EQ(MakeRunRecord("a b", cards, request, *ran.result).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      MakeRefusedRecord("a", cards, request, Status::Ok()).status().code(),
      ErrorCode::kInvalidArgument);
}

}  // namespace
}  // namespace imce
