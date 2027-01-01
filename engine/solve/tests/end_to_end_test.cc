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
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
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

// AddressSanitizer keeps freed blocks in its quarantine, which raises the
// process's peak resident set; see ExpectStoredAndReplayable().
#ifdef __SANITIZE_ADDRESS__
#define IMCE_SOLVE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IMCE_SOLVE_ASAN 1
#endif
#endif
#ifndef IMCE_SOLVE_ASAN
#define IMCE_SOLVE_ASAN 0
#endif

namespace imce {
namespace {

using internal_engine_solve_test::ExpectSameEvents;
using internal_engine_solve_test::ExpectSameResult;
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
using internal_engine_solve_test::Unsigned;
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
// Solve()'s in every field (strategy, steps, verdict and cost but peak
// memory). Under AddressSanitizer, for a specification that sets a memory
// budget (`memory_budget`), the replay's identity and result are not
// checked, and the test prints that for the file: the budget is assessed
// against the process's peak resident set, which the sanitizer's
// quarantine raises past the budget between the run and its replay.
void ExpectStoredAndReplayable(const std::vector<MethodCard>& cards,
                               const SolveOutcome& outcome,
                               const std::filesystem::path& file,
                               std::optional<std::uint64_t> memory_budget = {},
                               std::string_view name = {}) {
  ASSERT_TRUE(outcome.record.has_value());
  ASSERT_TRUE(outcome.result.has_value());
  ASSERT_FALSE(outcome.record_text.empty());
  WriteFile(file, outcome.record_text);
  const std::string stored = ReadFile(file);
  EXPECT_EQ(stored, outcome.record_text);
  Result<Json> read = ReadRunRecord(stored);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_TRUE(read->Equals(Get(outcome.record)));
  Result<ReplayReport> replay = ReplayRunRecord(cards, *read);
  ASSERT_TRUE(replay.ok()) << replay.status().message();
  if (IMCE_SOLVE_ASAN && memory_budget.has_value()) {
    std::printf(
        "AddressSanitizer: replay identity of a memory-budgeted run is not "
        "checked (%s: peak memory is the process high-water mark, which its "
        "quarantine raises: %" PRIu64 " B in the run, %" PRIu64
        " B in the replay, against the budget %" PRIu64 " B)\n",
        std::string(name).c_str(),
        Get(outcome.result).charges.peak_memory.bytes(),
        Get(replay->result).charges.peak_memory.bytes(), *memory_budget);
    return;
  }
  EXPECT_TRUE(replay->identical());
  for (const std::string& difference : replay->differences) {
    ADD_FAILURE() << "differs: " << difference;
  }
  ExpectSameResult(Get(replay->result), Get(outcome.result));
}

// The memory budget a specification sets (budget.memory_bytes), if any.
std::optional<std::uint64_t> MemoryBudget(std::string_view text) {
  const Result<Json> spec = ParseJson(text);
  if (!spec.ok()) {
    return std::nullopt;
  }
  const Result<const Json*> budget = spec->Find("budget");
  if (!budget.ok()) {
    return std::nullopt;
  }
  const Result<const Json*> bytes = (*budget)->Find("memory_bytes");
  if (!bytes.ok()) {
    return std::nullopt;
  }
  const Result<std::uint64_t> value = (*bytes)->AsUint64();
  return value.ok() ? std::optional<std::uint64_t>(*value) : std::nullopt;
}

// The RunOde() events of a stream of kRun events.
std::vector<RunEvent> RunEvents(const std::vector<SolveEvent>& events) {
  std::vector<RunEvent> run;
  for (const SolveEvent& event : events) {
    EXPECT_EQ(event.kind, SolveEventKind::kRun);
    run.push_back(event.run);
  }
  return run;
}

// Whether a cancellation requested at each event of an uncancelled stream
// stops the request, and at which event: the first safe point at or after
// it (request_started, selected, attempt_started, solved with the attempt's
// N steps, retry_scheduled; engine.run), or none.
std::vector<std::optional<std::size_t>> StopsAt(
    const std::vector<SolveEvent>& events) {
  std::vector<bool> safe(events.size(), false);
  std::uint64_t coarse = 0;
  for (std::size_t i = 0; i < events.size(); ++i) {
    const RunEvent& run = events[i].run;
    switch (run.kind) {
      case RunEventKind::kRequestStarted:
      case RunEventKind::kSelected:
      case RunEventKind::kRetryScheduled:
        safe[i] = true;
        break;
      case RunEventKind::kAttemptStarted:
        safe[i] = true;
        coarse = run.steps;
        break;
      case RunEventKind::kSolved:
        safe[i] = run.steps == coarse;
        break;
      default:
        break;
    }
  }
  std::vector<std::optional<std::size_t>> stops(events.size());
  std::optional<std::size_t> next;
  for (std::size_t i = events.size(); i-- > 0;) {
    if (safe[i]) {
      next = i;
    }
    stops[i] = next;
  }
  return stops;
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
      if (work_clock) {
        // The observer advanced the clock 1 us per accepted step: the
        // accepted steps it saw are those the solves counted, and the
        // record's wall time is their time.
        const OdeRunResult& result = Get(outcome->result);
        std::int64_t steps = 0;
        for (const OdeAttempt& attempt : result.attempts) {
          steps += attempt.time_work.steps;
        }
        EXPECT_GT(clock.accepted, 0);
        EXPECT_EQ(clock.accepted, steps);
        EXPECT_EQ(clock.clock.Now(), std::chrono::microseconds(steps));
        EXPECT_EQ(result.charges.wall_time, std::chrono::microseconds(steps));
        // The stored record holds that time too (checked directly, not only
        // through the replay, which AddressSanitizer runs leave unchecked
        // for memory-budgeted files).
        const Json& charges =
            Member(Member(Get(outcome->record), "run"), "charges");
        EXPECT_EQ(Unsigned(Member(charges, "wall_time_ns")),
                  static_cast<std::uint64_t>(
                      std::chrono::nanoseconds(std::chrono::microseconds(steps))
                          .count()));
      }
      ExpectStoredAndReplayable(
          cards, *outcome,
          scratch.path() / ("record-" + std::to_string(index++) + ".json"),
          MemoryBudget(text),
          file.filename().string() +
              (work_clock ? " (work clock)" : " (steady clock)"));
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
  EXPECT_EQ(recorder.events.back().kind, SolveEventKind::kRun);
  EXPECT_EQ(recorder.events.back().run.kind, RunEventKind::kAssessed);
  EXPECT_EQ(recorder.events.back().run.state, RunState::kStoppedByBudget);
  ExpectStoredAndReplayable(cards, *outcome, scratch.path() / "record.json");
}

// Cancellations: requested before the call, and at each event but
// `assessed` of an uncancelled run of the joint specification. Each stream
// ends with the terminal `assessed`. Where engine.run's safe points say the
// request stops (StopsAt() on the uncancelled stream: before the call, and
// at every event up to the last safe point), the events are those of the
// uncancelled stream up to that safe point, then `stopped` and `assessed`
// with state cancelled, and the result and the record say failed/cancelled;
// elsewhere the request completes with the uncancelled events. Each record
// is stored and replays identically.
TEST(EndToEnd, CancellationsEndWithTheTerminalEvent) {
  const std::vector<MethodCard> cards = OdeCards();
  const Scratch scratch("cancel");
  const std::string text =
      ReadFile(FixtureDirectory(true) / "A-joint-eps0.1.json");
  const ManualClock reference_clock;
  Recorder reference;
  Result<SolveOutcome> uncancelled =
      Solve(text, Options(cards, &reference_clock, &reference));
  ASSERT_TRUE(uncancelled.ok());
  ExpectWellFormedStream(reference.events);
  ASSERT_EQ(reference.events.back().run.kind, RunEventKind::kAssessed);
  EXPECT_EQ(Get(uncancelled->result).state, RunState::kCompleted);
  const std::size_t events = reference.events.size();
  ASSERT_GE(events, 7U);
  const std::vector<RunEvent> reference_run = RunEvents(reference.events);
  const std::vector<std::optional<std::size_t>> stops =
      StopsAt(reference.events);
  ASSERT_EQ(stops[0], std::optional<std::size_t>(0));

  std::size_t stopped_cases = 0;
  // Case `events - 1` (the index of `assessed`) stands for a cancellation
  // requested before the call, which stops at request_started.
  for (std::size_t at = 0; at < events; ++at) {
    const bool before = at == events - 1;
    SCOPED_TRACE(before ? std::string("before the call")
                        : "at event " + std::to_string(at));
    const std::optional<std::size_t> stop =
        before ? std::optional<std::size_t>(0) : stops[at];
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
    const OdeRunResult& result = Get(outcome->result);
    const Json& run = Member(Get(outcome->record), "run");
    // The delivered events are those of the result, field by field.
    const std::vector<RunEvent> delivered = RunEvents(recorder.events);
    ExpectSameEvents(delivered, result.events);
    if (stop.has_value()) {
      ++stopped_cases;
      ASSERT_EQ(recorder.events.size(), *stop + 3);
      // Up to the safe point, every field of the uncancelled events.
      ExpectSameEvents(
          std::vector<RunEvent>(
              delivered.begin(),
              delivered.begin() + static_cast<std::ptrdiff_t>(*stop + 1)),
          std::vector<RunEvent>(
              reference_run.begin(),
              reference_run.begin() + static_cast<std::ptrdiff_t>(*stop + 1)));
      EXPECT_EQ(recorder.events[*stop + 1].run.kind, RunEventKind::kStopped);
      EXPECT_EQ(recorder.events[*stop + 1].run.state, RunState::kCancelled);
      EXPECT_EQ(last.run.state, RunState::kCancelled);
      EXPECT_EQ(last.run.outcome, Outcome::kFailed);
      EXPECT_EQ(last.run.reason, FailureReason::kCancelled);
      EXPECT_EQ(result.state, RunState::kCancelled);
      EXPECT_EQ(result.verdict.outcome, Outcome::kFailed);
      EXPECT_EQ(result.verdict.reason, FailureReason::kCancelled);
      EXPECT_EQ(String(Member(run, "state")), "cancelled");
      EXPECT_EQ(String(Member(run, "outcome")), "failed");
      EXPECT_EQ(String(Member(run, "reason")), "cancelled");
    } else {
      // Every field of every uncancelled event.
      ExpectSameEvents(delivered, reference_run);
      EXPECT_EQ(result.state, RunState::kCompleted);
      EXPECT_EQ(String(Member(run, "state")), "completed");
    }
    ExpectStoredAndReplayable(
        cards, *outcome,
        scratch.path() / ("record-" + std::to_string(at) + ".json"));
  }
  // request_started, selected, attempt_started and the solve with N steps
  // are safe points, so at least the cancellations at events 0 to 3 and the
  // one before the call stop the request.
  EXPECT_GE(stopped_cases, 5U);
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
