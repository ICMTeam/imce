// SPDX-License-Identifier: Apache-2.0
// Helpers of the engine.solve tests: the method cards of
// catalog/methods/ode, the problem specification fixtures of contract
// 0.1.0, clocks, an event recorder, and a request of RunOde() built here
// from a specification's JSON (independently of the mapping of Solve()).
#ifndef IMCE_ENGINE_SOLVE_TESTS_SOLVE_TEST_UTIL_H_
#define IMCE_ENGINE_SOLVE_TESTS_SOLVE_TEST_UTIL_H_

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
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
#include "imce/engine/solve/solve.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"

namespace imce::internal_engine_solve_test {

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_SOLVE_REPOSITORY) / relative;
}

// The bytes of a file.
inline std::string ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  EXPECT_TRUE(in.good()) << path;
  std::ostringstream bytes;
  bytes << in.rdbuf();
  return bytes.str();
}

// Writes bytes to a file.
inline void WriteFile(const std::filesystem::path& path,
                      std::string_view bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(out.good()) << path;
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good()) << path;
}

// The problem specification fixtures of contract 0.1.0, by file name.
inline std::filesystem::path FixtureDirectory(bool valid) {
  return Repository(valid
                        ? "contracts/fixtures/0.1.0/valid/problem_specification"
                        : "contracts/fixtures/0.1.0/invalid/"
                          "problem_specification");
}

inline std::vector<std::filesystem::path> Fixtures(bool valid) {
  std::vector<std::filesystem::path> files;
  for (const auto& entry :
       std::filesystem::directory_iterator(FixtureDirectory(valid))) {
    if (entry.path().extension() == ".json") {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

// The method cards of catalog/methods/ode, sorted by id.
inline std::vector<MethodCard> OdeCards() {
  Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(Repository("catalog/methods/ode"));
  EXPECT_TRUE(cards.ok()) << cards.status().message();
  return cards.ok() ? std::move(cards).value() : std::vector<MethodCard>();
}

inline RecordProvenance TestProvenance() {
  return {"imce-test", "0123456789abcdef0123456789abcdef01234567"};
}

inline std::uint64_t Bits(double value) {
  return std::bit_cast<std::uint64_t>(value);
}

// ------------------------------------------------------------------ JSON

inline Json Parse(std::string_view text) {
  Result<Json> json = ParseJson(text);
  EXPECT_TRUE(json.ok()) << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

inline const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline bool Has(const Json& object, std::string_view key) {
  return object.Find(key).ok();
}

inline const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline double Number(const Json& value) {
  if (value.kind() == JsonKind::kInteger) {
    const Result<std::int64_t> integer = value.AsInt64();
    if (integer.ok()) {
      return static_cast<double>(*integer);
    }
    const Result<std::uint64_t> large = value.AsUint64();
    EXPECT_TRUE(large.ok());
    return large.ok() ? static_cast<double>(*large) : 0.0;
  }
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : 0.0;
}

inline std::uint64_t Unsigned(const Json& value) {
  const Result<std::uint64_t> integer = value.AsUint64();
  EXPECT_TRUE(integer.ok());
  return integer.ok() ? *integer : 0;
}

inline std::string String(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

// Canonical text with every `"peak_memory_bytes":<integer>` set to 0: peak
// memory is a measurement of the process, not of the request.
inline std::string WithoutPeakMemory(std::string text) {
  static constexpr std::string_view kKey = "\"peak_memory_bytes\":";
  std::size_t at = 0;
  while ((at = text.find(kKey, at)) != std::string::npos) {
    const std::size_t begin = at + kKey.size();
    std::size_t end = begin;
    while (end < text.size() && text[end] >= '0' && text[end] <= '9') {
      ++end;
    }
    text.replace(begin, end - begin, "0");
    at = begin;
  }
  return text;
}

// The value of an optional the test has asserted present; a default value
// and a failure when it is absent.
template <typename T>
const T& Get(const std::optional<T>& value) {
  if (!value.has_value()) {
    ADD_FAILURE() << "absent";
    static const T fallback{};
    return fallback;
  }
  return *value;
}

// --------------------------------------------------------- result fields

inline void ExpectSameDoubles(const std::vector<double>& a,
                              const std::vector<double>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(Bits(a[i]), Bits(b[i])) << i;
  }
}

inline void ExpectSameOptional(const std::optional<double>& a,
                               const std::optional<double>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    EXPECT_EQ(Bits(*a), Bits(*b));
  }
}

inline void ExpectSameCounts(const OdeWorkCounts& a, const OdeWorkCounts& b) {
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.nonlinear_solves, b.nonlinear_solves);
  EXPECT_EQ(a.newton_iterations, b.newton_iterations);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
}

inline void ExpectSameCounts(const std::optional<OdeWorkCounts>& a,
                             const std::optional<OdeWorkCounts>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    ExpectSameCounts(*a, *b);
  }
}

inline void ExpectSameTimeWork(const TimeWork& a, const TimeWork& b) {
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rejected_steps, b.rejected_steps);
  EXPECT_EQ(a.failed_steps, b.failed_steps);
  EXPECT_EQ(a.algebra.residual_evaluations, b.algebra.residual_evaluations);
  EXPECT_EQ(a.algebra.jacobian_evaluations, b.algebra.jacobian_evaluations);
  EXPECT_EQ(a.algebra.linear_solves, b.algebra.linear_solves);
  EXPECT_EQ(a.algebra.linear_unknowns, b.algebra.linear_unknowns);
  EXPECT_EQ(a.algebra.newton_iterations, b.algebra.newton_iterations);
  EXPECT_EQ(a.algebra.nonlinear_solves, b.algebra.nonlinear_solves);
  EXPECT_EQ(a.algebra.failed_nonlinear_solves,
            b.algebra.failed_nonlinear_solves);
}

inline void ExpectSameObserveWork(const ObserveWork& a, const ObserveWork& b) {
  EXPECT_EQ(a.values_read, b.values_read);
  EXPECT_EQ(a.samples, b.samples);
  EXPECT_EQ(a.calls, b.calls);
  EXPECT_EQ(a.failed_calls, b.failed_calls);
}

inline void ExpectSameEstimateWork(const EstimateWork& a,
                                   const EstimateWork& b) {
  EXPECT_EQ(a.observations, b.observations);
  EXPECT_EQ(a.observed_values, b.observed_values);
  EXPECT_EQ(a.assessments, b.assessments);
  EXPECT_EQ(a.unavailable, b.unavailable);
}

inline void ExpectSameCandidate(const OdeCandidate& x, const OdeCandidate& y) {
  EXPECT_EQ(x.card, y.card);
  EXPECT_EQ(x.card_index, y.card_index);
  EXPECT_EQ(x.estimator, y.estimator);
  EXPECT_EQ(x.coarse_steps, y.coarse_steps);
  EXPECT_EQ(Bits(x.step_over_scale), Bits(y.step_over_scale));
  EXPECT_EQ(x.regime, y.regime);
  ExpectSameDoubles(x.predicted_estimates, y.predicted_estimates);
  ExpectSameCounts(x.predicted_work, y.predicted_work);
  EXPECT_EQ(Bits(x.weighted_work), Bits(y.weighted_work));
  EXPECT_EQ(x.exclusion, y.exclusion);
}

// The strategy: the selection with every decision and candidate, and the
// retry. (These comparisons follow engine/record/tests/replay_test.cc.)
inline void ExpectSameStrategy(const OdeRunResult& a, const OdeRunResult& b) {
  ASSERT_EQ(a.selection.has_value(), b.selection.has_value());
  if (a.selection.has_value() && b.selection.has_value()) {
    const OdeSelection& x = *a.selection;
    const OdeSelection& y = *b.selection;
    ASSERT_EQ(x.filter.size(), y.filter.size());
    for (std::size_t i = 0; i < x.filter.size(); ++i) {
      EXPECT_EQ(x.filter[i].card, y.filter[i].card);
      EXPECT_EQ(x.filter[i].reason, y.filter[i].reason);
      EXPECT_EQ(x.filter[i].explanation, y.filter[i].explanation);
      EXPECT_EQ(x.filter[i].first_applicable_steps,
                y.filter[i].first_applicable_steps);
    }
    ASSERT_EQ(x.candidates.size(), y.candidates.size());
    for (std::size_t i = 0; i < x.candidates.size(); ++i) {
      ExpectSameCandidate(x.candidates[i], y.candidates[i]);
    }
    EXPECT_EQ(x.chosen, y.chosen);
    EXPECT_EQ(Bits(x.weights.rhs_evaluations), Bits(y.weights.rhs_evaluations));
    EXPECT_EQ(Bits(x.weights.jacobian_evaluations),
              Bits(y.weights.jacobian_evaluations));
    EXPECT_EQ(Bits(x.weights.linear_solves), Bits(y.weights.linear_solves));
    EXPECT_EQ(x.weights_source, y.weights_source);
  }
  EXPECT_EQ(a.retry, b.retry);
  EXPECT_EQ(a.retry_predicted_time, b.retry_predicted_time);
}

inline void ExpectSameEvents(const std::vector<RunEvent>& a,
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

inline void ExpectSameAttempt(const OdeAttempt& x, const OdeAttempt& y) {
  EXPECT_EQ(x.candidate, y.candidate);
  EXPECT_EQ(x.card, y.card);
  EXPECT_EQ(x.coarse_steps, y.coarse_steps);
  ExpectSameCounts(x.coarse_work, y.coarse_work);
  ExpectSameCounts(x.fine_work, y.fine_work);
  ExpectSameTimeWork(x.time_work, y.time_work);
  ExpectSameObserveWork(x.observe_work, y.observe_work);
  ExpectSameEstimateWork(x.estimate_work, y.estimate_work);
  ASSERT_EQ(x.estimates.size(), y.estimates.size());
  for (std::size_t t = 0; t < x.estimates.size(); ++t) {
    const ErrorAssessment& ex = x.estimates[t].assessment;
    const ErrorAssessment& ey = y.estimates[t].assessment;
    EXPECT_EQ(ex.reason(), ey.reason());
    ExpectSameOptional(ex.estimate(), ey.estimate());
    ExpectSameOptional(ex.difference(), ey.difference());
  }
  EXPECT_EQ(x.solve_status.code(), y.solve_status.code());
  EXPECT_EQ(x.solve_status.message(), y.solve_status.message());
  ExpectSameOptional(x.endpoint, y.endpoint);
  ExpectSameDoubles(x.samples, y.samples);
  EXPECT_EQ(x.time, y.time);
}

// The steps: the events and every attempt with its solves.
inline void ExpectSameSteps(const OdeRunResult& a, const OdeRunResult& b) {
  ExpectSameEvents(a.events, b.events);
  ASSERT_EQ(a.attempts.size(), b.attempts.size());
  for (std::size_t i = 0; i < a.attempts.size(); ++i) {
    ExpectSameAttempt(a.attempts[i], b.attempts[i]);
  }
}

inline void ExpectSameVerdict(const OdeRunResult& a, const OdeRunResult& b) {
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

inline void ExpectSameCost(const RunCharges& a, const RunCharges& b) {
  for (std::size_t p = 0; p < kRunPhases; ++p) {
    EXPECT_EQ(a.phase_time[p], b.phase_time[p]) << p;
  }
  EXPECT_EQ(a.wall_time, b.wall_time);
  ExpectSameTimeWork(a.time_work, b.time_work);
  ExpectSameObserveWork(a.observe_work, b.observe_work);
  ExpectSameCounts(a.solve_work, b.solve_work);
  ExpectSameEstimateWork(a.estimate_work, b.estimate_work);
  EXPECT_EQ(Bits(a.weighted_work), Bits(b.weighted_work));
}

// Every field of two results: strategy, steps, verdict and cost (peak
// memory, a measurement of the process, left out).
inline void ExpectSameResult(const OdeRunResult& a, const OdeRunResult& b) {
  ExpectSameStrategy(a, b);
  ExpectSameSteps(a, b);
  ExpectSameVerdict(a, b);
  ExpectSameCost(a.charges, b.charges);
}

// ------------------------------------------------------------- the request

// A request of RunOde() written here from a specification's JSON: mode,
// model, devices by name, one target per QoI in order (endpoint ->
// endpoint, samples -> sampled_max with its times), budget.
struct DirectRequest {
  std::string id;
  std::vector<std::string> device_names;
  std::vector<std::string_view> devices;
  std::vector<SelectTarget> targets;
  std::vector<double> times;
  OdeRunRequest request;

  explicit DirectRequest(const Json& spec) {
    id = String(Member(spec, "id"));
    request.mode = String(Member(spec, "mode")) == "benchmark"
                       ? RequestMode::kBenchmark
                       : RequestMode::kNormal;
    const Json& model = Member(spec, "model");
    request.model.epsilon = Number(Member(model, "epsilon"));
    request.model.initial_value = Number(Member(model, "initial_value"));
    request.model.start = Number(Member(Member(model, "interval"), "start"));
    request.model.end = Number(Member(Member(model, "interval"), "end"));
    const Json& qois = Member(spec, "qois");
    for (std::size_t k = 0; k < qois.size(); ++k) {
      const Json& qoi = Element(qois, k);
      const double tolerance = Number(Member(qoi, "tolerance"));
      if (String(Member(qoi, "observation")) == "endpoint") {
        targets.push_back({SelectQoi::kEndpoint, tolerance});
      } else {
        targets.push_back({SelectQoi::kSampledMax, tolerance});
        const Json& t = Member(qoi, "times");
        for (std::size_t j = 0; j < t.size(); ++j) {
          times.push_back(Number(Element(t, j)));
        }
      }
    }
    const Json& budget = Member(spec, "budget");
    const Json& names = Member(budget, "devices");
    for (std::size_t j = 0; j < names.size(); ++j) {
      device_names.push_back(String(Element(names, j)));
    }
    for (const std::string& name : device_names) {
      devices.push_back(name);
    }
    request.devices = devices;
    request.targets = targets;
    request.sample_times = times;
    request.budget.wall_time_seconds =
        Number(Member(budget, "wall_time_seconds"));
    request.budget.memory_bytes = Unsigned(Member(budget, "memory_bytes"));
  }
  DirectRequest(const DirectRequest&) = delete;
  DirectRequest& operator=(const DirectRequest&) = delete;
  DirectRequest(DirectRequest&&) = delete;
  DirectRequest& operator=(DirectRequest&&) = delete;
  ~DirectRequest() = default;
};

// ------------------------------------------------------------------ clocks

// A clock whose k-th reading (from 0) is Value(k), keeping every reading.
class SequenceClock final : public Clock {
 public:
  SequenceClock() = default;
  SequenceClock(const SequenceClock&) = delete;
  SequenceClock& operator=(const SequenceClock&) = delete;
  SequenceClock(SequenceClock&&) = delete;
  SequenceClock& operator=(SequenceClock&&) = delete;
  ~SequenceClock() override = default;

  // Increasing, with distinct gaps: 1000 k^2 + 7 k + 5000 nanoseconds.
  static Nanoseconds Value(std::size_t k) {
    const auto n = static_cast<std::int64_t>(k);
    return Nanoseconds((1000 * n * n) + (7 * n) + 5000);
  }

  Nanoseconds Now() const noexcept override {
    const std::lock_guard<std::mutex> lock(mutex_);
    const Nanoseconds value = Value(count_);
    ++count_;
    return value;
  }

  [[nodiscard]] std::size_t readings() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return count_;
  }

 private:
  mutable std::mutex mutex_;
  mutable std::size_t count_ = 0;
};

// A clock that reads 0 except from its second reading on, which read
// `jump`: time passes only between the first and second reading.
class JumpClock final : public Clock {
 public:
  explicit JumpClock(Nanoseconds jump) : jump_(jump) {}
  JumpClock(const JumpClock&) = delete;
  JumpClock& operator=(const JumpClock&) = delete;
  JumpClock(JumpClock&&) = delete;
  JumpClock& operator=(JumpClock&&) = delete;
  ~JumpClock() override = default;

  Nanoseconds Now() const noexcept override {
    return count_.fetch_add(1) == 0 ? Nanoseconds(0) : jump_;
  }

 private:
  Nanoseconds jump_;
  mutable std::atomic<std::size_t> count_{0};
};

// A clock that reads `low` at its first `count` readings and `high` after.
class BoundaryClock final : public Clock {
 public:
  BoundaryClock(Nanoseconds low, Nanoseconds high, std::size_t count)
      : low_(low), high_(high), count_(count) {}
  BoundaryClock(const BoundaryClock&) = delete;
  BoundaryClock& operator=(const BoundaryClock&) = delete;
  BoundaryClock(BoundaryClock&&) = delete;
  BoundaryClock& operator=(BoundaryClock&&) = delete;
  ~BoundaryClock() override = default;

  Nanoseconds Now() const noexcept override {
    return readings_.fetch_add(1) < count_ ? low_ : high_;
  }

  [[nodiscard]] std::size_t readings() const { return readings_.load(); }

 private:
  Nanoseconds low_;
  Nanoseconds high_;
  std::size_t count_;
  mutable std::atomic<std::size_t> readings_{0};
};

// A clock that stands still and, at its first and second reading, writes
// `first` and then `second` over the bytes of `text` at `offset` (the
// caller's buffer that Solve() reads): what Solve() parses shows when it
// read the text relative to those readings.
class OverwritingClock final : public Clock {
 public:
  OverwritingClock(std::string& text, std::size_t offset,
                   std::string_view first, std::string_view second)
      : text_(text), offset_(offset), first_(first), second_(second) {}
  OverwritingClock(const OverwritingClock&) = delete;
  OverwritingClock& operator=(const OverwritingClock&) = delete;
  OverwritingClock(OverwritingClock&&) = delete;
  OverwritingClock& operator=(OverwritingClock&&) = delete;
  ~OverwritingClock() override = default;

  Nanoseconds Now() const noexcept override {
    const std::size_t reading = readings_++;
    if (reading == 0) {
      text_.replace(offset_, first_.size(), first_);
    } else if (reading == 1) {
      text_.replace(offset_, second_.size(), second_);
    }
    return Nanoseconds(0);
  }

 private:
  std::string& text_;
  std::size_t offset_;
  std::string first_;
  std::string second_;
  mutable std::size_t readings_ = 0;
};

// A clock whose time is proportional to the work: a ManualClock that a step
// observer advances by `per_step` at every accepted step of every solve.
struct WorkClock {
  explicit WorkClock(Nanoseconds step) : per_step(step) {}
  ManualClock clock;
  Nanoseconds per_step;
  // The accepted steps the observer saw.
  std::int64_t accepted = 0;

  static void Notify(void* data, std::int64_t level, double time,
                     std::span<const double> state) noexcept {
    static_cast<void>(time);
    static_cast<void>(state);
    auto* self = static_cast<WorkClock*>(data);
    if (level > 0) {
      ++self->accepted;
      static_cast<void>(self->clock.Advance(self->per_step));
    }
  }
};

// ------------------------------------------------------------------ events

// Keeps every event; requests cancellation at the event with a given
// sequence.
struct Recorder {
  std::vector<SolveEvent> events;
  RunCancellation cancellation;
  std::optional<std::uint64_t> cancel_at;

  static void Notify(void* data, const SolveEvent& event) noexcept {
    auto* self = static_cast<Recorder*>(data);
    self->events.push_back(event);
    if (self->cancel_at == std::optional<std::uint64_t>(event.sequence)) {
      self->cancellation.Request();
    }
  }

  [[nodiscard]] SolveEventSink Sink() { return {&Recorder::Notify, this}; }
};

// Checks the invariants of every stream: consecutive sequence numbers from
// 0, exactly one terminal event and it is the last, a kRun event carries
// the sequence and elapsed time of its RunOde() event, and the terminal
// event is `assessed`, `refused` or `failed`.
inline void ExpectWellFormedStream(const std::vector<SolveEvent>& events) {
  ASSERT_FALSE(events.empty());
  std::size_t terminals = 0;
  for (std::size_t i = 0; i < events.size(); ++i) {
    const SolveEvent& event = events[i];
    EXPECT_EQ(event.sequence, i);
    if (event.kind == SolveEventKind::kRun) {
      EXPECT_EQ(event.run.sequence, i);
      EXPECT_EQ(event.elapsed, event.run.elapsed);
      EXPECT_EQ(event.code, ErrorCode::kOk);
      EXPECT_EQ(event.terminal, event.run.kind == RunEventKind::kAssessed);
    } else {
      EXPECT_TRUE(event.terminal);
      EXPECT_NE(event.code, ErrorCode::kOk);
    }
    if (event.terminal) {
      ++terminals;
    }
  }
  EXPECT_EQ(terminals, 1U);
  EXPECT_TRUE(events.back().terminal);
}

inline SolveOptions Options(std::span<const MethodCard> cards,
                            const Clock* clock, Recorder* recorder) {
  SolveOptions options;
  options.cards = cards;
  options.provenance = TestProvenance();
  options.clock = clock;
  if (recorder != nullptr) {
    options.sink = recorder->Sink();
    options.cancellation = &recorder->cancellation;
  }
  return options;
}

// The text of a fixture with every occurrence of `from` replaced by `to`
// (each must occur).
inline std::string Replace(std::string text, std::string_view from,
                           std::string_view to) {
  const std::size_t first = text.find(from);
  EXPECT_NE(first, std::string::npos) << from;
  for (std::size_t at = first; at != std::string::npos;
       at = text.find(from, at + to.size())) {
    text.replace(at, from.size(), to);
  }
  return text;
}

}  // namespace imce::internal_engine_solve_test

#endif  // IMCE_ENGINE_SOLVE_TESTS_SOLVE_TEST_UTIL_H_
