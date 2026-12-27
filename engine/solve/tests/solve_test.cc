// SPDX-License-Identifier: Apache-2.0
// Acceptance A1 of CTX-E-API: Solve(specification text, options) parses,
// validates, selects, runs, assesses and returns the record; every cost from
// parsing on is charged (R10).
//
// The expected records come from the stages run here one by one on a
// request of RunOde() that the test builds from the specification's JSON
// itself (solve_test_util.h, DirectRequest), and the expected times from the
// readings of test clocks.
#include "imce/engine/solve/solve.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/request/request.h"
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/records/schema.h"
#include "solve_test_util.h"

namespace imce {
namespace {

using internal_engine_solve_test::Bits;
using internal_engine_solve_test::BoundaryClock;
using internal_engine_solve_test::DirectRequest;
using internal_engine_solve_test::Element;
using internal_engine_solve_test::ExpectSameEvents;
using internal_engine_solve_test::ExpectSameResult;
using internal_engine_solve_test::ExpectWellFormedStream;
using internal_engine_solve_test::Fixtures;
using internal_engine_solve_test::Get;
using internal_engine_solve_test::JumpClock;
using internal_engine_solve_test::Member;
using internal_engine_solve_test::Number;
using internal_engine_solve_test::OdeCards;
using internal_engine_solve_test::Options;
using internal_engine_solve_test::OverwritingClock;
using internal_engine_solve_test::Parse;
using internal_engine_solve_test::ReadFile;
using internal_engine_solve_test::Recorder;
using internal_engine_solve_test::Replace;
using internal_engine_solve_test::SequenceClock;
using internal_engine_solve_test::String;
using internal_engine_solve_test::TestProvenance;
using internal_engine_solve_test::Unsigned;
using internal_engine_solve_test::WithoutPeakMemory;

constexpr std::string_view kEndpointFixture = "A-endpoint-eps0.01.json";

std::string Fixture(std::string_view name) {
  return ReadFile(internal_engine_solve_test::FixtureDirectory(true) /
                  std::string(name));
}

std::size_t PhaseIndex(RunPhase phase) {
  return static_cast<std::size_t>(phase);
}

// Every valid family A specification: the record Solve() returns is the
// record of the stages run one by one (RunOde() on the request written here
// from the specification, MakeRunRecord() with the specification's id), with
// equal canonical text but for peak memory; its request is the
// specification's; it was read and validated (the normalised request), a
// candidate was selected, an attempt ran its two solves and estimated, and
// it was assessed.
TEST(Solve, RunsEveryStageOfEveryValidSpecification) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::vector<std::filesystem::path> files = Fixtures(true);
  ASSERT_EQ(files.size(), 4U);
  for (const std::filesystem::path& file : files) {
    SCOPED_TRACE(file.filename().string());
    const std::string text = ReadFile(file);
    const Json spec = Parse(text);

    // Time stands still on both clocks, so every event time is 0.
    const ManualClock clock;
    Recorder recorder;
    Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    EXPECT_FALSE(outcome->refusal.has_value());
    ASSERT_TRUE(outcome->request.has_value());
    EXPECT_EQ(Get(outcome->request).id, String(Member(spec, "id")));
    ASSERT_TRUE(outcome->record.has_value());
    ASSERT_TRUE(outcome->result.has_value());

    const DirectRequest direct(spec);
    const ManualClock direct_clock;
    RunControl control;
    control.clock = &direct_clock;
    Result<OdeRunResult> run = RunOde(cards, direct.request, control);
    ASSERT_TRUE(run.ok()) << run.status().message();
    Result<Json> record =
        MakeRunRecord(direct.id, TestProvenance(), cards, direct.request, *run);
    ASSERT_TRUE(record.ok()) << record.status().message();
    Result<std::string> expected = WriteRunRecord(*record);
    ASSERT_TRUE(expected.ok());
    EXPECT_EQ(WithoutPeakMemory(outcome->record_text),
              WithoutPeakMemory(*expected));
    Result<std::string> written = WriteRunRecord(Get(outcome->record));
    ASSERT_TRUE(written.ok());
    EXPECT_EQ(*written, outcome->record_text);

    // The record's request is the specification's.
    const Json& req = Member(Get(outcome->record), "request");
    const Json& model = Member(spec, "model");
    EXPECT_EQ(Bits(Number(Member(Member(req, "model"), "epsilon"))),
              Bits(Number(Member(model, "epsilon"))));
    EXPECT_EQ(Bits(Number(Member(Member(req, "model"), "initial_value"))),
              Bits(Number(Member(model, "initial_value"))));
    EXPECT_EQ(Bits(Number(Member(Member(req, "model"), "start"))),
              Bits(Number(Member(Member(model, "interval"), "start"))));
    EXPECT_EQ(Bits(Number(Member(Member(req, "model"), "end"))),
              Bits(Number(Member(Member(model, "interval"), "end"))));
    EXPECT_EQ(String(Member(req, "mode")), String(Member(spec, "mode")));
    const Json& qois = Member(spec, "qois");
    const Json& targets = Member(req, "targets");
    ASSERT_EQ(targets.size(), qois.size());
    for (std::size_t k = 0; k < qois.size(); ++k) {
      const Json& qoi = Element(qois, k);
      const Json& target = Element(targets, k);
      EXPECT_EQ(String(Member(target, "qoi")),
                String(Member(qoi, "observation")) == "endpoint"
                    ? "endpoint"
                    : "sampled_max");
      EXPECT_EQ(Bits(Number(Member(target, "tolerance"))),
                Bits(Number(Member(qoi, "tolerance"))));
    }
    const Json& budget = Member(spec, "budget");
    EXPECT_EQ(Bits(Number(Member(Member(req, "budget"), "wall_time_seconds"))),
              Bits(Number(Member(budget, "wall_time_seconds"))));
    EXPECT_EQ(Unsigned(Member(Member(req, "budget"), "memory_bytes")),
              Unsigned(Member(budget, "memory_bytes")));
    EXPECT_EQ(Member(Get(outcome->record), "id").Equals(Member(spec, "id")),
              true);

    // Selected, ran, estimated and assessed.
    const OdeRunResult& result = Get(outcome->result);
    ASSERT_TRUE(result.selection.has_value());
    EXPECT_TRUE(Get(result.selection).chosen.has_value());
    ASSERT_FALSE(result.attempts.empty());
    EXPECT_TRUE(result.attempts.front().coarse_work.has_value());
    EXPECT_TRUE(result.attempts.front().fine_work.has_value());
    EXPECT_EQ(result.attempts.front().estimates.size(), qois.size());
    EXPECT_EQ(result.state, RunState::kCompleted);
    std::vector<RunEventKind> kinds;
    for (const SolveEvent& event : recorder.events) {
      ASSERT_EQ(event.kind, SolveEventKind::kRun);
      kinds.push_back(event.run.kind);
    }
    ASSERT_GE(kinds.size(), 6U);
    EXPECT_EQ(kinds[0], RunEventKind::kRequestStarted);
    EXPECT_EQ(kinds[1], RunEventKind::kSelected);
    EXPECT_EQ(kinds[2], RunEventKind::kAttemptStarted);
    EXPECT_EQ(kinds[3], RunEventKind::kSolved);
    EXPECT_EQ(kinds[4], RunEventKind::kSolved);
    EXPECT_EQ(kinds[5], RunEventKind::kEstimated);
    EXPECT_EQ(kinds.back(), RunEventKind::kAssessed);
    EXPECT_EQ(recorder.events.size(), result.events.size());
  }
}

// R10: the clock's first reading is the zero of the record's times. With a
// clock whose k-th reading is v_k, Solve() reads v_0 first, v_1 once
// validation ends, v_{i+1} at RunOde()'s event i >= 1 (event 0 takes v_0)
// and the last reading at the end: the record's wall time runs from v_0 to
// `assessed`, the `selection` phase holds the reading of the text, and
// nothing is read that the record or the outcome does not account for.
TEST(Solve, ChargesFromTheFirstReading) {
  const std::vector<MethodCard> cards = OdeCards();
  for (const std::string_view name :
       {kEndpointFixture, std::string_view("A-joint-eps0.1.json")}) {
    SCOPED_TRACE(name);
    const SequenceClock clock;
    Recorder recorder;
    Result<SolveOutcome> outcome =
        Solve(Fixture(name), Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_TRUE(outcome->result.has_value());
    const OdeRunResult& result = Get(outcome->result);
    const std::size_t events = result.events.size();
    ASSERT_EQ(clock.readings(), events + 2);
    const Nanoseconds v0 = SequenceClock::Value(0);
    EXPECT_EQ(result.events[0].elapsed, Nanoseconds(0));
    for (std::size_t i = 1; i < events; ++i) {
      EXPECT_EQ(result.events[i].elapsed, SequenceClock::Value(i + 1) - v0)
          << i;
    }
    EXPECT_EQ(outcome->read_time, SequenceClock::Value(1) - v0);
    EXPECT_EQ(outcome->total_time, SequenceClock::Value(events + 1) - v0);
    EXPECT_EQ(result.charges.wall_time, SequenceClock::Value(events) - v0);
    EXPECT_EQ(result.charges.phase_time[PhaseIndex(RunPhase::kSelection)],
              SequenceClock::Value(2) - v0);
    EXPECT_GT(result.charges.phase_time[PhaseIndex(RunPhase::kSelection)],
              outcome->read_time);
    Nanoseconds sum{0};
    for (const Nanoseconds phase : result.charges.phase_time) {
      sum += phase;
    }
    EXPECT_EQ(sum, result.charges.wall_time);
    // The record holds the same times.
    const Json& run = Member(Get(outcome->record), "run");
    const Json& charges = Member(run, "charges");
    EXPECT_EQ(Unsigned(Member(charges, "wall_time_ns")),
              static_cast<std::uint64_t>(result.charges.wall_time.count()));
    const Json& recorded_events = Member(run, "events");
    ASSERT_EQ(recorded_events.size(), events);
    for (std::size_t i = 0; i < events; ++i) {
      EXPECT_EQ(Unsigned(Member(Element(recorded_events, i), "elapsed_ns")),
                static_cast<std::uint64_t>(result.events[i].elapsed.count()));
    }
  }
}

// R10: the time spent reading the text counts against the budget. Time
// passes only between Solve()'s first and second reading (10 s while the
// text is read and validated); a budget of 5 s stops the request at the
// first safe point after `request_started` with no solve, while a budget of
// 20 s lets it complete.
TEST(Solve, ReadingCountsAgainstTheBudget) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::string base = Fixture(kEndpointFixture);
  {
    const JumpClock clock(std::chrono::seconds(10));
    Recorder recorder;
    Result<SolveOutcome> outcome = Solve(
        Replace(base, "\"wall_time_seconds\": 10", "\"wall_time_seconds\": 5"),
        Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_TRUE(outcome->result.has_value());
    const OdeRunResult& result = Get(outcome->result);
    EXPECT_EQ(outcome->read_time, std::chrono::seconds(10));
    EXPECT_EQ(result.state, RunState::kStoppedByBudget);
    EXPECT_EQ(result.verdict.outcome, Outcome::kBudgetExceeded);
    EXPECT_TRUE(result.attempts.empty());
    ASSERT_EQ(result.events.size(), 4U);
    EXPECT_EQ(result.events[1].kind, RunEventKind::kSelected);
    EXPECT_EQ(result.events[1].elapsed, std::chrono::seconds(10));
    EXPECT_EQ(result.events[2].kind, RunEventKind::kStopped);
    EXPECT_EQ(result.events[3].kind, RunEventKind::kAssessed);
    EXPECT_EQ(result.charges.wall_time, std::chrono::seconds(10));
    EXPECT_EQ(String(Member(Member(Get(outcome->record), "run"), "outcome")),
              "budget_exceeded");
  }
  {
    const JumpClock clock(std::chrono::seconds(10));
    Recorder recorder;
    Result<SolveOutcome> outcome = Solve(
        Replace(base, "\"wall_time_seconds\": 10", "\"wall_time_seconds\": 20"),
        Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_TRUE(outcome->result.has_value());
    EXPECT_EQ(Get(outcome->result).state, RunState::kCompleted);
    EXPECT_FALSE(Get(outcome->result).attempts.empty());
    EXPECT_EQ(Get(outcome->result).charges.wall_time, std::chrono::seconds(10));
  }
}

// R10 on the steady clock: a specification padded with 4 MiB of blanks
// takes measurable time to read; that time is part of the `selection`
// phase, the phases add up to the wall time, and the outcome's total time
// covers the wall time.
TEST(Solve, SteadyClockChargesTheReading) {
  const std::vector<MethodCard> cards = OdeCards();
  std::string text = Fixture(kEndpointFixture);
  text.insert(1, std::string(std::size_t{4} << 20U, ' '));
  Recorder recorder;
  Result<SolveOutcome> outcome =
      Solve(text, Options(cards, nullptr, &recorder));
  ASSERT_TRUE(outcome.ok()) << outcome.status().message();
  ExpectWellFormedStream(recorder.events);
  ASSERT_TRUE(outcome->result.has_value());
  const RunCharges& charges = Get(outcome->result).charges;
  EXPECT_GT(outcome->read_time, Nanoseconds(0));
  EXPECT_GE(charges.phase_time[PhaseIndex(RunPhase::kSelection)],
            outcome->read_time);
  Nanoseconds sum{0};
  for (const Nanoseconds phase : charges.phase_time) {
    sum += phase;
  }
  EXPECT_EQ(sum, charges.wall_time);
  EXPECT_GE(outcome->total_time, charges.wall_time);
}

// A refused specification is an outcome: its refusal carries the code and
// every reason ReadProblemRequest() gives, there is no record and no result,
// and the stream is one terminal `refused` event with the code.
TEST(Solve, RefusesEveryInvalidSpecification) {
  const std::vector<MethodCard> cards = OdeCards();
  std::vector<std::pair<std::string, std::string>> cases;
  for (const std::filesystem::path& file : Fixtures(false)) {
    cases.emplace_back(file.filename().string(), ReadFile(file));
  }
  ASSERT_EQ(cases.size(), 15U);
  cases.emplace_back("not UTF-8", std::string("{\"id\": \"\xff\"}"));
  cases.emplace_back("not JSON", std::string("{"));
  cases.emplace_back("empty", std::string());
  bool saw_version = false;
  bool saw_encoding = false;
  for (const auto& [name, text] : cases) {
    SCOPED_TRACE(name);
    std::vector<RecordViolation> expected_violations;
    const Result<ProblemRequest> expected =
        ReadProblemRequest(text, &expected_violations);
    ASSERT_FALSE(expected.ok());
    const ManualClock clock;
    Recorder recorder;
    Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_TRUE(outcome->refusal.has_value());
    EXPECT_EQ(Get(outcome->refusal).status.code(), expected.status().code());
    EXPECT_EQ(Get(outcome->refusal).status.message(),
              expected.status().message());
    ASSERT_EQ(Get(outcome->refusal).violations.size(),
              expected_violations.size());
    EXPECT_FALSE(expected_violations.empty());
    for (std::size_t i = 0; i < expected_violations.size(); ++i) {
      EXPECT_EQ(Get(outcome->refusal).violations[i].pointer,
                expected_violations[i].pointer);
      EXPECT_EQ(Get(outcome->refusal).violations[i].keyword,
                expected_violations[i].keyword);
      EXPECT_EQ(Get(outcome->refusal).violations[i].message,
                expected_violations[i].message);
    }
    EXPECT_FALSE(outcome->request.has_value());
    EXPECT_FALSE(outcome->record.has_value());
    EXPECT_TRUE(outcome->record_text.empty());
    EXPECT_FALSE(outcome->result.has_value());
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kRefused);
    EXPECT_EQ(recorder.events[0].code, expected.status().code());
    saw_version |= expected.status().code() == ErrorCode::kVersion;
    saw_encoding |= expected.status().code() == ErrorCode::kEncoding;
  }
  EXPECT_TRUE(saw_version);
  EXPECT_TRUE(saw_encoding);
}

// Two QoIs of one observation cannot be mapped onto RunOde()'s targets: the
// request is read and refused with kUnsupported, the violation `supported`
// at the second QoI, no record, and one terminal `refused` event.
TEST(Solve, RefusesTwoQoisOfOneObservation) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::string endpoint = Fixture(kEndpointFixture);
  const std::string two_endpoints = Replace(
      endpoint, "\"tolerance\": 0.001\n    }\n  ]",
      "\"tolerance\": 0.001\n    },\n    {\"id\": \"second\", \"observation\": "
      "\"endpoint\", \"metric\": \"max_abs\", \"tolerance\": 0.01}\n  ]");
  const std::string two_samples = Replace(
      endpoint, "\"tolerance\": 0.001\n    }\n  ]",
      "\"tolerance\": 0.001\n    },\n    {\"id\": \"s1\", \"observation\": "
      "\"samples\", \"times\": [0.5], \"interpolation\": \"linear\", "
      "\"metric\": \"max_abs\", \"tolerance\": 0.01},\n    {\"id\": \"s2\", "
      "\"observation\": \"samples\", \"times\": [0.25, 0.75], "
      "\"interpolation\": \"linear\", \"metric\": \"max_abs\", "
      "\"tolerance\": 0.01}\n  ]");
  for (const auto& [text, pointer] :
       {std::pair<std::string, std::string>{two_endpoints, "/qois/1"},
        std::pair<std::string, std::string>{two_samples, "/qois/2"}}) {
    SCOPED_TRACE(pointer);
    ASSERT_TRUE(ReadProblemRequest(text).ok());
    const ManualClock clock;
    Recorder recorder;
    Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_TRUE(outcome->refusal.has_value());
    EXPECT_EQ(Get(outcome->refusal).status.code(), ErrorCode::kUnsupported);
    ASSERT_EQ(Get(outcome->refusal).violations.size(), 1U);
    EXPECT_EQ(Get(outcome->refusal).violations[0].pointer, pointer);
    EXPECT_EQ(Get(outcome->refusal).violations[0].keyword, "supported");
    EXPECT_TRUE(outcome->request.has_value());
    EXPECT_FALSE(outcome->record.has_value());
    EXPECT_FALSE(outcome->result.has_value());
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kRefused);
    EXPECT_EQ(recorder.events[0].code, ErrorCode::kUnsupported);
  }
}

// Invalid options are a failure of the call, not of the request: no card,
// an empty engine version, a commit of 39 digits and one with an upper-case
// digit each return kInvalidArgument after one terminal `failed` event.
TEST(Solve, FailsOnInvalidOptions) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::string text = Fixture(kEndpointFixture);
  for (int which = 0; which < 4; ++which) {
    SCOPED_TRACE(which);
    const ManualClock clock;
    Recorder recorder;
    SolveOptions options = Options(cards, &clock, &recorder);
    switch (which) {
      case 0:
        options.cards = {};
        break;
      case 1:
        options.provenance.engine_version.clear();
        break;
      case 2:
        options.provenance.commit.pop_back();
        break;
      default:
        options.provenance.commit[0] = 'A';
        break;
    }
    const Result<SolveOutcome> outcome = Solve(text, options);
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kInvalidArgument);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kFailed);
    EXPECT_EQ(recorder.events[0].code, ErrorCode::kInvalidArgument);
  }
}

// R10, the order of the readings: the clock overwrites the tolerance in the
// caller's text with 0.002 at its first reading and with 0.007 at its
// second; the request Solve() parsed has 0.002, so the text was read after
// the first reading and before the second.
TEST(Solve, ReadsTheTextBetweenTheFirstTwoReadings) {
  const std::vector<MethodCard> cards = OdeCards();
  std::string text = Fixture(kEndpointFixture);
  text = Replace(text, "\"tolerance\": 0.001", "\"tolerance\": 0.005");
  const std::size_t offset = text.find("0.005");
  ASSERT_NE(offset, std::string::npos);
  const OverwritingClock clock(text, offset, "0.002", "0.007");
  Recorder recorder;
  Result<SolveOutcome> outcome = Solve(text, Options(cards, &clock, &recorder));
  ASSERT_TRUE(outcome.ok()) << outcome.status().message();
  ExpectWellFormedStream(recorder.events);
  const ProblemRequest& request = Get(outcome->request);
  ASSERT_EQ(request.qois.size(), 1U);
  EXPECT_EQ(Bits(request.qois[0].tolerance), Bits(0.002));
  EXPECT_EQ(
      Bits(Number(Member(
          Element(Member(Member(Get(outcome->record), "request"), "targets"),
                  0),
          "tolerance"))),
      Bits(0.002));
}

// R10 when the request stops at `request_started`: with cancellation
// requested before the call and 10 s passing while the text is read, the
// events are request_started, stopped (at 10 s) and assessed, and the 10 s
// are charged to `control`, the phase of `stopped`, with nothing charged to
// `selection`; the wall time is 10 s.
TEST(Solve, ChargesTheReadingToControlWhenCancelledBeforeTheCall) {
  const std::vector<MethodCard> cards = OdeCards();
  const JumpClock clock(std::chrono::seconds(10));
  Recorder recorder;
  recorder.cancellation.Request();
  Result<SolveOutcome> outcome =
      Solve(Fixture(kEndpointFixture), Options(cards, &clock, &recorder));
  ASSERT_TRUE(outcome.ok()) << outcome.status().message();
  ExpectWellFormedStream(recorder.events);
  const OdeRunResult& result = Get(outcome->result);
  ASSERT_EQ(result.events.size(), 3U);
  EXPECT_EQ(result.events[0].kind, RunEventKind::kRequestStarted);
  EXPECT_EQ(result.events[1].kind, RunEventKind::kStopped);
  EXPECT_EQ(result.events[1].elapsed, std::chrono::seconds(10));
  EXPECT_EQ(result.events[2].kind, RunEventKind::kAssessed);
  EXPECT_EQ(result.state, RunState::kCancelled);
  EXPECT_EQ(outcome->read_time, std::chrono::seconds(10));
  EXPECT_EQ(result.charges.phase_time[PhaseIndex(RunPhase::kControl)],
            std::chrono::seconds(10));
  EXPECT_EQ(result.charges.phase_time[PhaseIndex(RunPhase::kSelection)],
            Nanoseconds(0));
  EXPECT_EQ(result.charges.wall_time, std::chrono::seconds(10));
}

// Times that cannot be measured fail the call: a clock that reads -1 ns and
// then the largest Nanoseconds overflows the difference (kOverflow) at the
// end of validation, inside RunOde(), at the end after `assessed`, and at a
// refusal; a clock that goes back fails with kInternal. Every stream stays
// well formed: `failed` (elapsed 0 when its own time overflows) is
// terminal, except after `assessed`, which stays the terminal event.
TEST(Solve, FailsOnTimesThatCannotBeMeasured) {
  const std::vector<MethodCard> cards = OdeCards();
  const std::string text = Fixture(kEndpointFixture);
  const Nanoseconds low(-1);
  const Nanoseconds high = Nanoseconds::max();
  // The events of the request when every reading is equal.
  std::size_t events = 0;
  {
    const ManualClock still;
    const Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &still, nullptr));
    ASSERT_TRUE(outcome.ok());
    events = Get(outcome->result).events.size();
  }
  {
    SCOPED_TRACE("at the end of validation");
    const BoundaryClock clock(low, high, 1);
    Recorder recorder;
    const Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kOverflow);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kFailed);
    EXPECT_EQ(recorder.events[0].code, ErrorCode::kOverflow);
    EXPECT_EQ(recorder.events[0].elapsed, Nanoseconds(0));
  }
  {
    SCOPED_TRACE("inside RunOde()");
    const BoundaryClock clock(low, high, 2);
    Recorder recorder;
    const Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kOverflow);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 2U);
    EXPECT_EQ(recorder.events[0].run.kind, RunEventKind::kRequestStarted);
    EXPECT_EQ(recorder.events[1].kind, SolveEventKind::kFailed);
    EXPECT_EQ(recorder.events[1].code, ErrorCode::kOverflow);
  }
  {
    SCOPED_TRACE("after assessed");
    const BoundaryClock clock(low, high, events + 1);
    Recorder recorder;
    const Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kOverflow);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), events);
    EXPECT_EQ(recorder.events.back().run.kind, RunEventKind::kAssessed);
    // No reading after the one that overflowed.
    EXPECT_EQ(clock.readings(), events + 2);
  }
  {
    SCOPED_TRACE("at a refusal");
    const BoundaryClock clock(low, high, 2);
    Recorder recorder;
    const Result<SolveOutcome> outcome =
        Solve("{", Options(cards, &clock, &recorder));
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kOverflow);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kFailed);
    EXPECT_EQ(recorder.events[0].code, ErrorCode::kOverflow);
  }
  {
    SCOPED_TRACE("a clock that goes back");
    const BoundaryClock clock(Nanoseconds(5), Nanoseconds(0), 1);
    Recorder recorder;
    const Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_FALSE(outcome.ok());
    EXPECT_EQ(outcome.status().code(), ErrorCode::kInternal);
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].code, ErrorCode::kInternal);
  }
}

// Callbacks that change the caller's cards and options; the sink keeps
// every event and the sequence of the event it first meddled at.
struct Meddler {
  std::vector<MethodCard>* cards = nullptr;
  SolveOptions* options = nullptr;
  bool done = false;
  std::vector<SolveEvent> events;
  std::optional<std::uint64_t> meddled_at;

  void Meddle() {
    if (done) {
      return;
    }
    done = true;
    std::swap((*cards)[0].id, (*cards)[1].id);
    options->provenance.commit = "ffffffffffffffffffffffffffffffffffffffff";
    options->provenance.engine_version = "changed";
  }
  static void Notify(void* data, const SolveEvent& event) noexcept {
    auto* self = static_cast<Meddler*>(data);
    self->events.push_back(event);
    if (!self->done) {
      self->meddled_at = event.sequence;
    }
    self->Meddle();
  }
  // Keeps the event without meddling (the step-observer case).
  static void Keep(void* data, const SolveEvent& event) noexcept {
    static_cast<Meddler*>(data)->events.push_back(event);
  }
  static void Observe(void* data, std::int64_t level, double time,
                      std::span<const double> state) noexcept {
    static_cast<void>(level);
    static_cast<void>(time);
    static_cast<void>(state);
    static_cast<Meddler*>(data)->Meddle();
  }
};

// R11: a sink (at `request_started`) or a step observer (at its first call)
// that swaps the ids of two of the caller's cards and changes the caller's
// provenance changes nothing: the record equals, but for peak memory, the
// record of an undisturbed call, names the original cards and provenance,
// and replays identically with the original cards; the stream the sink
// receives is well formed, ends with `assessed` and equals the undisturbed
// call's events.
TEST(Solve, CallbacksThatChangeTheInputsChangeNothing) {
  const std::vector<MethodCard> original = OdeCards();
  ASSERT_GE(original.size(), 2U);
  const std::string text = Fixture("A-joint-eps0.1.json");
  const ManualClock clock;
  Result<SolveOutcome> baseline =
      Solve(text, Options(original, &clock, nullptr));
  ASSERT_TRUE(baseline.ok());
  for (const bool by_sink : {true, false}) {
    SCOPED_TRACE(by_sink ? "sink" : "step observer");
    std::vector<MethodCard> cards = original;
    SolveOptions options = Options(cards, &clock, nullptr);
    Meddler meddler;
    meddler.cards = &cards;
    meddler.options = &options;
    if (by_sink) {
      options.sink = {&Meddler::Notify, &meddler};
    } else {
      options.sink = {&Meddler::Keep, &meddler};
      options.step_observer = {&Meddler::Observe, &meddler};
    }
    Result<SolveOutcome> outcome = Solve(text, options);
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    EXPECT_TRUE(meddler.done);
    ExpectWellFormedStream(meddler.events);
    ASSERT_FALSE(meddler.events.empty());
    EXPECT_EQ(meddler.events.back().kind, SolveEventKind::kRun);
    EXPECT_EQ(meddler.events.back().run.kind, RunEventKind::kAssessed);
    if (by_sink) {
      EXPECT_EQ(meddler.meddled_at, std::optional<std::uint64_t>(0));
      EXPECT_EQ(meddler.events.front().run.kind, RunEventKind::kRequestStarted);
    }
    std::vector<RunEvent> delivered;
    delivered.reserve(meddler.events.size());
    for (const SolveEvent& event : meddler.events) {
      delivered.push_back(event.run);
    }
    ExpectSameEvents(delivered, Get(baseline->result).events);
    EXPECT_NE(cards[0].id, original[0].id);
    EXPECT_EQ(WithoutPeakMemory(outcome->record_text),
              WithoutPeakMemory(baseline->record_text));
    ExpectSameResult(Get(outcome->result), Get(baseline->result));
    const Json& provenance = Member(Get(outcome->record), "provenance");
    EXPECT_EQ(String(Member(provenance, "commit")), TestProvenance().commit);
    EXPECT_EQ(String(Member(provenance, "engine_version")),
              TestProvenance().engine_version);
    Result<ReplayReport> replay =
        ReplayRunRecord(original, Get(outcome->record));
    ASSERT_TRUE(replay.ok()) << replay.status().message();
    EXPECT_TRUE(replay->identical());
  }
}

TEST(Solve, NamesEventKinds) {
  EXPECT_EQ(SolveEventKindName(SolveEventKind::kRun), "run");
  EXPECT_EQ(SolveEventKindName(SolveEventKind::kRefused), "refused");
  EXPECT_EQ(SolveEventKindName(SolveEventKind::kFailed), "failed");
}

}  // namespace
}  // namespace imce
