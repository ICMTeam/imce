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

// A clock whose time is proportional to the work: a ManualClock that a step
// observer advances by `per_step` at every accepted step of every solve.
struct WorkClock {
  explicit WorkClock(Nanoseconds step) : per_step(step) {}
  ManualClock clock;
  Nanoseconds per_step;

  static void Notify(void* data, std::int64_t level, double time,
                     std::span<const double> state) noexcept {
    static_cast<void>(time);
    static_cast<void>(state);
    auto* self = static_cast<WorkClock*>(data);
    if (level > 0) {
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
