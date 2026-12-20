// SPDX-License-Identifier: Apache-2.0
// Helpers of the engine.record tests: the method cards of
// catalog/methods/ode, the frozen weights read from ode_rule.json, clocks,
// a sink that cancels at a given event, and the requests of the fixtures
// (each written here, with the outcome the test expects of it).
#ifndef IMCE_ENGINE_RECORD_TESTS_RECORD_TEST_UTIL_H_
#define IMCE_ENGINE_RECORD_TESTS_RECORD_TEST_UTIL_H_

#include <atomic>
#include <bit>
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
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"

namespace imce::internal_engine_record_test {

// The largest file read (expected.json has about 0.2 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_RECORD_REPOSITORY) / relative;
}

inline Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

inline const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline double Number(const Json& value) {
  if (value.kind() == JsonKind::kInteger) {
    const Result<std::int64_t> integer = value.AsInt64();
    EXPECT_TRUE(integer.ok());
    return integer.ok() ? static_cast<double>(*integer) : 0.0;
  }
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : 0.0;
}

// The method cards of catalog/methods/ode, sorted by id.
inline std::vector<MethodCard> OdeCards() {
  Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(Repository("catalog/methods/ode"));
  EXPECT_TRUE(cards.ok()) << cards.status().message();
  return cards.ok() ? std::move(cards).value() : std::vector<MethodCard>();
}

// The observation set of benchmark A at eps = 1 (expected.json).
inline std::vector<double> ObservationSet() {
  const Json expected = ReadJson("benchmarks/references/A/expected.json");
  const Json& set = Member(Member(expected, "observation_sets"), "1");
  const Json& t = Member(set, "t");
  std::vector<double> times;
  for (std::size_t j = 0; j < t.size(); ++j) {
    const Result<const Json*> element = t.At(j);
    EXPECT_TRUE(element.ok());
    times.push_back(element.ok() ? Number(**element) : 0.0);
  }
  return times;
}

// The frozen weights, read from ode_rule.json (not from the code).
inline WorkWeights FrozenWeights() {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& weights = Member(rule, "weights");
  return {Number(Member(weights, "rhs_evaluations")),
          Number(Member(weights, "jacobian_evaluations")),
          Number(Member(weights, "linear_solves"))};
}

// The weighted work, computed here.
inline double Weighted(const OdeWorkCounts& counts,
                       const WorkWeights& weights) {
  return (weights.rhs_evaluations *
          static_cast<double>(counts.rhs_evaluations)) +
         (weights.jacobian_evaluations *
          static_cast<double>(counts.jacobian_evaluations)) +
         (weights.linear_solves * static_cast<double>(counts.linear_solves));
}

// A clock that advances by a fixed tick at every reading.
class TickingClock final : public Clock {
 public:
  explicit TickingClock(Nanoseconds tick) : tick_(tick.count()) {}
  TickingClock(const TickingClock&) = delete;
  TickingClock& operator=(const TickingClock&) = delete;
  TickingClock(TickingClock&&) = delete;
  TickingClock& operator=(TickingClock&&) = delete;
  ~TickingClock() override = default;

  Nanoseconds Now() const noexcept override {
    return Nanoseconds(now_.fetch_add(tick_));
  }

 private:
  std::int64_t tick_;
  mutable std::atomic<std::int64_t> now_{0};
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

// A sink that requests cancellation at the event with a given sequence.
struct Canceller {
  RunCancellation cancellation;
  std::optional<std::uint64_t> at;

  static void Notify(void* data, const RunEvent& event) noexcept {
    auto* self = static_cast<Canceller*>(data);
    if (self->at == std::optional<std::uint64_t>(event.sequence)) {
      self->cancellation.Request();
    }
  }
};

// The inputs of a request, owned here.
struct Case {
  std::string name;
  double eps = 1.0;
  std::vector<double> times;
  std::vector<SelectTarget> targets;
  std::vector<std::string_view> devices{"cpu"};
  double budget_seconds = 1000.0;
  std::uint64_t memory_bytes = std::uint64_t{1} << 40U;  // 1 TiB

  [[nodiscard]] OdeRunRequest Request() const {
    OdeRunRequest request;
    request.model.epsilon = eps;
    request.devices = devices;
    request.targets = targets;
    request.sample_times = times;
    request.budget.wall_time_seconds = budget_seconds;
    request.budget.memory_bytes = memory_bytes;
    return request;
  }
};

// How a fixture is run.
enum class Drive : std::uint8_t {
  kSteady,   // the steady clock
  kTicking,  // one millisecond per reading
  kWork,     // one microsecond per accepted step, events take no time
};

// The predicted estimate of forward Euler with N = 10 for a target (eps = 1),
// times (1 + 1e-9): a tolerance at which the selection chooses that
// candidate and the realised estimate misses it, so the run retries (the
// engine.run fixture RetryCase).
inline double RetryTolerance(const std::vector<MethodCard>& cards,
                             SelectQoi qoi) {
  const std::string_view devices[] = {"cpu"};
  const SelectTarget probe[] = {{qoi, 1.0}};
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = 1.0;
  query.devices = devices;
  query.targets = probe;
  const Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok());
  if (selection.ok()) {
    for (const OdeCandidate& candidate : selection->candidates) {
      if (candidate.card == "ode.forward_euler" &&
          candidate.coarse_steps == 10) {
        return candidate.predicted_estimates.at(0) * (1.0 + 1e-9);
      }
    }
  }
  ADD_FAILURE() << "no forward Euler candidate with N = 10";
  return 1.0;
}

// The provenance of the records of the tests.
inline RecordProvenance TestProvenance() {
  return {"imce-test", "0123456789abcdef0123456789abcdef01234567"};
}

// The bits of a double, so that equal means bit-identical.
inline std::uint64_t Bits(double value) {
  return std::bit_cast<std::uint64_t>(value);
}

// The end of the JSON value that starts at `at` in canonical text.
inline std::size_t ValueEnd(std::string_view text, std::size_t at) {
  int depth = 0;
  bool quoted = false;
  for (std::size_t i = at; i < text.size(); ++i) {
    const char c = text[i];
    if (quoted) {
      if (c == '\\') {
        ++i;
      } else if (c == '"') {
        quoted = false;
        if (depth == 0) {
          return i + 1;
        }
      }
      continue;
    }
    if (c == '"') {
      quoted = true;
    } else if (c == '[' || c == '{') {
      ++depth;
    } else if (c == ']' || c == '}') {
      if (depth == 0) {
        return i;
      }
      if (--depth == 0) {
        return i + 1;
      }
    } else if (c == ',' && depth == 0) {
      return i;
    }
  }
  return text.size();
}

// Where the first member `key` after `anchor` starts in `text` (its
// quotation mark), or npos.
inline std::size_t MemberAt(std::string_view text, std::string_view anchor,
                            std::string_view key) {
  const std::size_t at = text.find(anchor);
  EXPECT_NE(at, std::string_view::npos) << anchor;
  const std::string member = "\"" + std::string(key) + "\":";
  const std::size_t where = at == std::string_view::npos
                                ? std::string_view::npos
                                : text.find(member, at);
  EXPECT_NE(where, std::string_view::npos) << key;
  return where;
}

// `text` with the value of the first member `key` after `anchor` replaced
// by `value` (only that value changes).
inline std::string WithValue(std::string text, std::string_view anchor,
                             std::string_view key, std::string_view value) {
  const std::size_t where = MemberAt(text, anchor, key);
  if (where != std::string::npos) {
    const std::size_t begin = where + key.size() + 3;
    text.replace(begin, ValueEnd(text, begin) - begin, value);
  }
  return text;
}

// The value text of the first member `key` after `anchor`.
inline std::string ValueText(std::string_view text, std::string_view anchor,
                             std::string_view key) {
  const std::size_t where = MemberAt(text, anchor, key);
  if (where == std::string_view::npos) {
    return {};
  }
  const std::size_t begin = where + key.size() + 3;
  return std::string(text.substr(begin, ValueEnd(text, begin) - begin));
}

// `text` without the first member `key` after `anchor` (only that member
// goes).
inline std::string Without(std::string text, std::string_view anchor,
                           std::string_view key) {
  std::size_t begin = MemberAt(text, anchor, key);
  if (begin == std::string::npos) {
    return text;
  }
  std::size_t end = ValueEnd(text, begin + key.size() + 3);
  if (end < text.size() && text[end] == ',') {
    ++end;
  } else if (begin > 0 && text[begin - 1] == ',') {
    --begin;
  }
  text.erase(begin, end - begin);
  return text;
}

}  // namespace imce::internal_engine_record_test

#endif  // IMCE_ENGINE_RECORD_TESTS_RECORD_TEST_UTIL_H_
