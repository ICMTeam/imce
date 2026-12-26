// SPDX-License-Identifier: Apache-2.0
// Acceptance A2 of CTX-E-API: an end-to-end test runs family A from a
// specification JSON file to a stored, replayable record; refusals and
// cancellations end the event stream with a terminal event.
//
// Each case reads a specification file, calls Solve(), stores the record's
// text in a file, reads the file back with ReadRunRecord() and replays it
// with ReplayRunRecord() (engine.record), which must report every group
// identical.
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/record/record.h"
#include "imce/engine/run/run.h"
#include "imce/engine/solve/solve.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "solve_test_util.h"

namespace imce {
namespace {

using internal_engine_solve_test::ExpectWellFormedStream;
using internal_engine_solve_test::FixtureDirectory;
using internal_engine_solve_test::Fixtures;
using internal_engine_solve_test::Get;
using internal_engine_solve_test::JumpClock;
using internal_engine_solve_test::Member;
using internal_engine_solve_test::OdeCards;
using internal_engine_solve_test::Options;
using internal_engine_solve_test::ReadFile;
using internal_engine_solve_test::Recorder;
using internal_engine_solve_test::Replace;
using internal_engine_solve_test::String;
using internal_engine_solve_test::WorkClock;
using internal_engine_solve_test::WriteFile;

// A directory of its own under the system's temporary directory, removed
// at the end of the test.
class Scratch {
 public:
  explicit Scratch(std::string_view name)
      : path_(std::filesystem::temp_directory_path() /
              ("imce-engine-solve-" + std::string(name) + "-" +
               std::to_string(std::chrono::steady_clock::now()
                                  .time_since_epoch()
                                  .count()))) {
    std::filesystem::create_directories(path_);
  }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
  Scratch(Scratch&&) = delete;
  Scratch& operator=(Scratch&&) = delete;
  ~Scratch() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }
  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

// Stores the record of `outcome` in a file, reads it back and replays it:
// the file's bytes are the record's text, it reads back as the same
// document, and the replay is identical in every group, its result equal to
// Solve()'s in its events, attempts and verdict.
void ExpectStoredAndReplayable(const std::vector<MethodCard>& cards,
                               const SolveOutcome& outcome,
                               const std::filesystem::path& file) {
  ASSERT_TRUE(outcome.record.has_value());
  ASSERT_FALSE(outcome.record_text.empty());
  WriteFile(file, outcome.record_text);
  const std::string stored = ReadFile(file);
  EXPECT_EQ(stored, outcome.record_text);
  Result<Json> read = ReadRunRecord(stored);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_TRUE(read->Equals(Get(outcome.record)));
  Result<ReplayReport> replay = ReplayRunRecord(cards, *read);
  ASSERT_TRUE(replay.ok()) << replay.status().message();
  EXPECT_TRUE(replay->identical());
  for (const std::string& difference : replay->differences) {
    ADD_FAILURE() << "differs: " << difference;
  }
  if (outcome.result.has_value()) {
    ASSERT_TRUE(replay->result.has_value());
    EXPECT_EQ(Get(replay->result).events.size(),
              Get(outcome.result).events.size());
    EXPECT_EQ(Get(replay->result).attempts.size(),
              Get(outcome.result).attempts.size());
    EXPECT_EQ(Get(replay->result).verdict.outcome,
              Get(outcome.result).verdict.outcome);
    EXPECT_EQ(Get(replay->result).state, Get(outcome.result).state);
  }
}

// Every valid family A specification file, on the steady clock and on a
// clock advanced by the work (1 us per accepted step): the record is stored
// and replays identically, and the stream ends with the terminal
// `assessed`.
TEST(EndToEnd, EverySpecificationFileToAReplayableRecord) {
  const std::vector<MethodCard> cards = OdeCards();
  const Scratch scratch("records");
  std::size_t index = 0;
  for (const std::filesystem::path& file : Fixtures(true)) {
    for (const bool work_clock : {false, true}) {
      SCOPED_TRACE(file.filename().string() +
                   (work_clock ? " (work clock)" : " (steady clock)"));
      const std::string text = ReadFile(file);
      WorkClock clock(std::chrono::microseconds(1));
      Recorder recorder;
      SolveOptions options =
          Options(cards, work_clock ? &clock.clock : nullptr, &recorder);
      if (work_clock) {
        options.step_observer = {&WorkClock::Notify, &clock};
      }
      Result<SolveOutcome> outcome = Solve(text, options);
      ASSERT_TRUE(outcome.ok()) << outcome.status().message();
      ExpectWellFormedStream(recorder.events);
      EXPECT_EQ(recorder.events.back().kind, SolveEventKind::kRun);
      EXPECT_EQ(recorder.events.back().run.kind, RunEventKind::kAssessed);
      EXPECT_FALSE(outcome->refusal.has_value());
      ExpectStoredAndReplayable(
          cards, *outcome,
          scratch.path() / ("record-" + std::to_string(index++) + ".json"));
    }
  }
}

// A request stopped by its budget (10 s pass while the text is read, the
// budget is 5 s) is stored and replays identically.
TEST(EndToEnd, BudgetStopToAReplayableRecord) {
  const std::vector<MethodCard> cards = OdeCards();
  const Scratch scratch("budget");
  const std::string text =
      Replace(ReadFile(FixtureDirectory(true) / "A-endpoint-eps0.01.json"),
              "\"wall_time_seconds\": 10", "\"wall_time_seconds\": 5");
  const JumpClock clock(std::chrono::seconds(10));
  Recorder recorder;
  Result<SolveOutcome> outcome = Solve(text, Options(cards, &clock, &recorder));
  ASSERT_TRUE(outcome.ok()) << outcome.status().message();
  ExpectWellFormedStream(recorder.events);
  ASSERT_TRUE(outcome->result.has_value());
  EXPECT_EQ(Get(outcome->result).state, RunState::kStoppedByBudget);
  ExpectStoredAndReplayable(cards, *outcome, scratch.path() / "record.json");
}

// Cancellations: requested before the call, and at each event of an
// uncancelled run of the joint specification but `assessed`. Each stream
// ends with the terminal `assessed`; when a safe point follows the
// cancelled event, a `stopped` event with state `cancelled` precedes it and
// the request is failed/cancelled; each record is stored and replays
// identically.
TEST(EndToEnd, CancellationsEndWithTheTerminalEvent) {
  const std::vector<MethodCard> cards = OdeCards();
  const Scratch scratch("cancel");
  const std::filesystem::path file =
      FixtureDirectory(true) / "A-joint-eps0.1.json";
  const std::string text = ReadFile(file);
  const ManualClock reference_clock;
  Recorder reference;
  Result<SolveOutcome> uncancelled =
      Solve(text, Options(cards, &reference_clock, &reference));
  ASSERT_TRUE(uncancelled.ok());
  const std::size_t events = reference.events.size();
  ASSERT_GE(events, 7U);

  std::size_t cancelled = 0;
  // at == events - 1 (the index of `assessed`) stands for a cancellation
  // requested before the call.
  for (std::size_t at = 0; at <= events - 1; ++at) {
    const bool before = at == events - 1;
    SCOPED_TRACE(before ? std::string("before the call")
                        : "at event " + std::to_string(at));
    const ManualClock clock;
    Recorder recorder;
    if (before) {
      recorder.cancellation.Request();
    } else {
      recorder.cancel_at = at;
    }
    Result<SolveOutcome> outcome =
        Solve(text, Options(cards, &clock, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    const SolveEvent& last = recorder.events.back();
    EXPECT_EQ(last.kind, SolveEventKind::kRun);
    EXPECT_EQ(last.run.kind, RunEventKind::kAssessed);
    ASSERT_TRUE(outcome->result.has_value());
    const bool stopped = recorder.events.size() >= 2 &&
                         recorder.events[recorder.events.size() - 2].run.kind ==
                             RunEventKind::kStopped;
    if (stopped) {
      ++cancelled;
      EXPECT_EQ(recorder.events[recorder.events.size() - 2].run.state,
                RunState::kCancelled);
      EXPECT_EQ(last.run.state, RunState::kCancelled);
      EXPECT_EQ(Get(outcome->result).verdict.outcome, Outcome::kFailed);
      EXPECT_EQ(Get(outcome->result).verdict.reason, FailureReason::kCancelled);
      EXPECT_EQ(String(Member(Member(Get(outcome->record), "run"), "state")),
                "cancelled");
    } else {
      EXPECT_EQ(Get(outcome->result).state, RunState::kCompleted);
    }
    if (before) {
      ASSERT_EQ(recorder.events.size(), 3U);
      EXPECT_EQ(recorder.events[0].run.kind, RunEventKind::kRequestStarted);
      EXPECT_TRUE(stopped);
    }
    ExpectStoredAndReplayable(
        cards, *outcome,
        scratch.path() / ("record-" + std::to_string(at) + ".json"));
  }
  // request_started, selected, attempt_started and the solve with N steps
  // are each followed by a safe point, and so is the call itself.
  EXPECT_GE(cancelled, 5U);
}

// Refusals: an invalid specification file, a file that is not JSON and a
// specification with two endpoint QoIs each end the stream with one
// terminal `refused` event and give no record.
TEST(EndToEnd, RefusalsEndWithTheTerminalEvent) {
  const std::vector<MethodCard> cards = OdeCards();
  const Scratch scratch("refusals");
  const std::string valid =
      ReadFile(FixtureDirectory(true) / "A-endpoint-eps0.01.json");
  const std::vector<std::string> texts = {
      ReadFile(FixtureDirectory(false) / "tolerance-zero.json"),
      std::string("[1, 2"),
      Replace(valid, "\"tolerance\": 0.001\n    }\n  ]",
              "\"tolerance\": 0.001\n    },\n    {\"id\": \"again\", "
              "\"observation\": \"endpoint\", \"metric\": \"max_abs\", "
              "\"tolerance\": 0.01}\n  ]")};
  for (std::size_t i = 0; i < texts.size(); ++i) {
    SCOPED_TRACE(i);
    const std::filesystem::path file =
        scratch.path() / ("spec-" + std::to_string(i) + ".json");
    WriteFile(file, texts[i]);
    Recorder recorder;
    Result<SolveOutcome> outcome =
        Solve(ReadFile(file), Options(cards, nullptr, &recorder));
    ASSERT_TRUE(outcome.ok()) << outcome.status().message();
    ExpectWellFormedStream(recorder.events);
    ASSERT_EQ(recorder.events.size(), 1U);
    EXPECT_EQ(recorder.events[0].kind, SolveEventKind::kRefused);
    ASSERT_TRUE(outcome->refusal.has_value());
    EXPECT_EQ(recorder.events[0].code, Get(outcome->refusal).status.code());
    EXPECT_FALSE(outcome->record.has_value());
  }
}

}  // namespace
}  // namespace imce
