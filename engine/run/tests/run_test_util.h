// SPDX-License-Identifier: Apache-2.0
// Helpers of the engine.run tests: reading repository JSON files (benchmark
// A, the frozen rule, the interface files) with foundation.io, loading the
// method cards of catalog/methods/ode, a ticking clock and solves made here.
#ifndef IMCE_ENGINE_RUN_TESTS_RUN_TEST_UTIL_H_
#define IMCE_ENGINE_RUN_TESTS_RUN_TEST_UTIL_H_

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce::internal_engine_run_test {

// The largest file read (expected.json has about 0.2 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_RUN_REPOSITORY) / relative;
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

inline bool Has(const Json& object, std::string_view key) {
  return object.Find(key).ok();
}

inline std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

// A JSON number as a double; an integer (for example `10`) is converted.
inline double Number(const Json& value) {
  if (value.kind() == JsonKind::kInteger) {
    const Result<std::int64_t> integer = value.AsInt64();
    EXPECT_TRUE(integer.ok());
    return integer.ok() ? static_cast<double>(*integer) : std::nan("");
  }
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

inline std::int64_t Integer(const Json& value) {
  const Result<std::int64_t> integer = value.AsInt64();
  EXPECT_TRUE(integer.ok());
  return integer.ok() ? *integer : -1;
}

inline const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

// The strings of a JSON array, in order.
inline std::vector<std::string> Strings(const Json& array) {
  EXPECT_EQ(array.kind(), JsonKind::kArray);
  std::vector<std::string> out;
  out.reserve(array.size());
  for (std::size_t i = 0; i < array.size(); ++i) {
    out.push_back(Text(Element(array, i)));
  }
  return out;
}

// The method cards of catalog/methods/ode, sorted by id.
inline std::vector<MethodCard> OdeCards() {
  Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(Repository("catalog/methods/ode"));
  EXPECT_TRUE(cards.ok()) << cards.status().message();
  return cards.ok() ? std::move(cards).value() : std::vector<MethodCard>();
}

// A value of an enumeration outside its enumerators: what a refusal test is
// about.
template <typename Enum>
Enum OutOfRange(int value) {
  // A value outside the enumeration is what the refusal tests are about.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<Enum>(value);
}

// A clock that advances by a fixed tick at every reading: the n-th reading
// (from 0) is start + n tick. engine.run reads its clock once per event, so
// event k has elapsed k tick.
class TickingClock final : public Clock {
 public:
  explicit TickingClock(Nanoseconds tick,
                        Nanoseconds start = Nanoseconds::zero())
      : tick_(tick.count()), now_(start.count()) {}
  TickingClock(const TickingClock&) = delete;
  TickingClock& operator=(const TickingClock&) = delete;
  TickingClock(TickingClock&&) = delete;
  TickingClock& operator=(TickingClock&&) = delete;
  ~TickingClock() override = default;

  Nanoseconds Now() const noexcept override {
    return Nanoseconds(now_.fetch_add(tick_));
  }

  std::int64_t readings() const { return (now_.load() - first_) / tick_; }

 private:
  std::int64_t tick_;
  mutable std::atomic<std::int64_t> now_;
  std::int64_t first_ = now_.load();
};

inline constexpr Nanoseconds kTick{1000000};  // 1 ms

// The observation set of benchmark A at a scale (expected.json).
inline std::vector<double> ObservationSet(std::string_view eps_text) {
  const Json expected = ReadJson("benchmarks/references/A/expected.json");
  const Json& set =
      Member(Member(expected, "observation_sets"), std::string(eps_text));
  const Json& t = Member(set, "t");
  std::vector<double> times;
  times.reserve(t.size());
  for (std::size_t j = 0; j < t.size(); ++j) {
    times.push_back(Number(Element(t, j)));
  }
  EXPECT_EQ(static_cast<std::int64_t>(times.size()),
            Integer(Member(set, "count")));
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

inline ArrayView<double, 1> ViewOf(std::vector<double>& values) {
  const Result<Extents<1>> extents =
      MakeExtents(static_cast<extent_t>(values.size()));
  const Result<Layout<1>> layout = MakeLayout(*extents, LayoutLeft{});
  Result<ArrayView<double, 1>> view = MakeArrayView(
      View<double>(values.data(), static_cast<index_t>(values.size()),
                   MemorySpace::kHost),
      *layout);
  EXPECT_TRUE(view.ok());
  return *view;
}

// The kernels.time method of a card id (written here).
inline OdeMethod MethodOf(std::string_view card) {
  if (card == "ode.forward_euler") {
    return OdeMethod::kForwardEuler;
  }
  if (card == "ode.backward_euler") {
    return OdeMethod::kBackwardEuler;
  }
  EXPECT_EQ(card, "ode.heun_euler_21");
  return OdeMethod::kHeunEuler21;
}

// A solve made here with Solve() of solvers.ode, independently of
// engine.run.
struct Direct {
  bool ok = false;
  double endpoint = 0.0;
  std::vector<double> samples;
  OdeWorkCounts work;
  TimeWork time_work;
  ObserveWork observe_work;
};

inline Direct SolveHere(std::string_view card, double eps, std::uint64_t steps,
                        std::vector<double> times) {
  RelaxationModel model;
  model.epsilon = eps;
  OdeStrategy strategy;
  strategy.method = MethodOf(card);
  strategy.steps = static_cast<std::int64_t>(steps);
  OdeContext context;
  Direct run;
  OdeSolution solution;
  if (!times.empty()) {
    context.sample_times = ViewOf(times);
    run.samples.assign(times.size(), 0.0);
    solution.samples = ViewOf(run.samples);
  }
  run.ok = Solve(model, strategy, context, solution).ok();
  run.endpoint = solution.endpoint;
  const TimeWork& time = solution.time_work;
  run.work.steps = static_cast<std::uint64_t>(time.steps);
  run.work.rhs_evaluations = static_cast<std::uint64_t>(time.rhs_evaluations);
  run.work.jacobian_evaluations =
      static_cast<std::uint64_t>(time.jacobian_evaluations);
  run.work.nonlinear_solves =
      static_cast<std::uint64_t>(time.algebra.nonlinear_solves);
  run.work.newton_iterations =
      static_cast<std::uint64_t>(time.algebra.newton_iterations);
  run.work.linear_solves =
      static_cast<std::uint64_t>(time.algebra.linear_solves);
  run.time_work = solution.time_work;
  run.observe_work = solution.observe_work;
  return run;
}

// Every counter of kernels.time and kernels.observe, summed here.
inline TimeWork SumTime(const TimeWork& a, const TimeWork& b) {
  TimeWork s;
  s.rhs_evaluations = a.rhs_evaluations + b.rhs_evaluations;
  s.jacobian_evaluations = a.jacobian_evaluations + b.jacobian_evaluations;
  s.steps = a.steps + b.steps;
  s.rejected_steps = a.rejected_steps + b.rejected_steps;
  s.failed_steps = a.failed_steps + b.failed_steps;
  s.algebra.residual_evaluations =
      a.algebra.residual_evaluations + b.algebra.residual_evaluations;
  s.algebra.jacobian_evaluations =
      a.algebra.jacobian_evaluations + b.algebra.jacobian_evaluations;
  s.algebra.linear_solves = a.algebra.linear_solves + b.algebra.linear_solves;
  s.algebra.linear_unknowns =
      a.algebra.linear_unknowns + b.algebra.linear_unknowns;
  s.algebra.newton_iterations =
      a.algebra.newton_iterations + b.algebra.newton_iterations;
  s.algebra.nonlinear_solves =
      a.algebra.nonlinear_solves + b.algebra.nonlinear_solves;
  s.algebra.failed_nonlinear_solves =
      a.algebra.failed_nonlinear_solves + b.algebra.failed_nonlinear_solves;
  return s;
}

inline ObserveWork SumObserve(const ObserveWork& a, const ObserveWork& b) {
  return {a.values_read + b.values_read, a.samples + b.samples,
          a.calls + b.calls, a.failed_calls + b.failed_calls};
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

// A clock whose time is proportional to the work: a ManualClock that a step
// observer advances by `per_step` at every accepted step of every solve.
// Reading it does not advance it, so events take no time and a solve with n
// steps takes n per_step.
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
  RunControl control() {
    RunControl made;
    made.clock = &clock;
    made.step_observer = {&WorkClock::Notify, this};
    return made;
  }
};

inline constexpr Nanoseconds kPerStep{1000};  // 1 us per step

// ceil(time * weight / done), as a time.
inline Nanoseconds Scaled(Nanoseconds time, double weight, double done) {
  return Nanoseconds(static_cast<std::int64_t>(
      std::ceil(static_cast<double>(time.count()) * weight / done)));
}

inline OdeWorkCounts Sum(const OdeWorkCounts& a, const OdeWorkCounts& b) {
  return {a.steps + b.steps,
          a.rhs_evaluations + b.rhs_evaluations,
          a.jacobian_evaluations + b.jacobian_evaluations,
          a.nonlinear_solves + b.nonlinear_solves,
          a.newton_iterations + b.newton_iterations,
          a.linear_solves + b.linear_solves};
}

inline void ExpectSameWork(const OdeWorkCounts& a, const OdeWorkCounts& b) {
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.nonlinear_solves, b.nonlinear_solves);
  EXPECT_EQ(a.newton_iterations, b.newton_iterations);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
}

// The safety factor of a card's step-doubling estimator (from the card).
inline double SafetyOf(const MethodCard& card) {
  for (const CardEstimator& estimator : card.estimators) {
    if (estimator.id == "global_step_doubling") {
      return estimator.safety_factor;
    }
  }
  ADD_FAILURE() << card.id << " has no global_step_doubling";
  return 1.0;
}

// The step-doubling estimate of a target, computed here from two solves:
// s max_i |O_N - O_2N| / (2^p - 1).
inline double EstimateHere(const MethodCard& card, SelectQoi qoi,
                           const Direct& coarse, const Direct& fine) {
  double d = 0.0;
  if (qoi == SelectQoi::kEndpoint) {
    d = std::abs(coarse.endpoint - fine.endpoint);
  } else {
    for (std::size_t i = 0; i < coarse.samples.size(); ++i) {
      d = std::max(d, std::abs(coarse.samples[i] - fine.samples[i]));
    }
  }
  return SafetyOf(card) * d /
         (std::pow(2.0, static_cast<double>(card.order)) - 1.0);
}

// A sink that keeps every event and can request cancellation at the event
// with a given sequence number.
struct Recorder {
  std::vector<RunEvent> events;
  RunCancellation* cancellation = nullptr;
  std::uint64_t cancel_at = ~std::uint64_t{0};

  static void Notify(void* data, const RunEvent& event) noexcept {
    auto* self = static_cast<Recorder*>(data);
    self->events.push_back(event);
    if (self->cancellation != nullptr && event.sequence == self->cancel_at) {
      self->cancellation->Request();
    }
  }
  RunEventSink sink() { return {&Recorder::Notify, this}; }
};

// The kinds of a list of events.
inline std::vector<RunEventKind> KindsOf(const std::vector<RunEvent>& events) {
  std::vector<RunEventKind> kinds;
  kinds.reserve(events.size());
  for (const RunEvent& event : events) {
    kinds.push_back(event.kind);
  }
  return kinds;
}

// Whether two events are equal field by field.
inline bool SameEvent(const RunEvent& a, const RunEvent& b) {
  return a.sequence == b.sequence && a.kind == b.kind &&
         a.attempt == b.attempt && a.elapsed == b.elapsed &&
         a.steps == b.steps && a.state == b.state && a.outcome == b.outcome &&
         a.reason == b.reason;
}

// The fixed request of the fixtures: eps = 1, one target (endpoint by
// default, or sampled_max) whose tolerance is the predicted estimate of
// forward Euler with N = 10 times (1 + 1e-9), so that SelectOde() chooses
// that candidate; its realised estimate exceeds the tolerance, so the run
// retries with N' = 20 (checked by the tests).
struct Case {
  double eps = 1.0;
  std::vector<double> times;
  std::vector<SelectTarget> targets;
  std::vector<std::string_view> devices{"cpu"};
};

inline Case RetryCase(const std::vector<MethodCard>& cards,
                      SelectQoi qoi = SelectQoi::kEndpoint) {
  Case made;
  made.times = ObservationSet("1");
  const SelectTarget probe[] = {{qoi, 1.0}};
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = made.eps;
  query.devices = made.devices;
  query.targets = probe;
  const Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok());
  if (selection.ok()) {
    for (const OdeCandidate& candidate : selection->candidates) {
      if (candidate.card == "ode.forward_euler" &&
          candidate.coarse_steps == 10) {
        made.targets.push_back(
            {qoi, candidate.predicted_estimates.at(0) * (1.0 + 1e-9)});
      }
    }
  }
  EXPECT_EQ(made.targets.size(), 1U);
  return made;
}

inline OdeRunRequest RequestOf(const Case& c, double budget_seconds = 1000.0) {
  OdeRunRequest request;
  request.model.epsilon = c.eps;
  request.devices = c.devices;
  request.targets = c.targets;
  request.sample_times = c.times;
  request.budget.wall_time_seconds = budget_seconds;
  request.budget.memory_bytes = std::uint64_t{1} << 40;  // 1 TiB
  return request;
}

// The card of an id.
inline const MethodCard& CardOf(const std::vector<MethodCard>& cards,
                                std::string_view id) {
  for (const MethodCard& card : cards) {
    if (card.id == id) {
      return card;
    }
  }
  ADD_FAILURE() << "no card " << id;
  return cards.front();
}

}  // namespace imce::internal_engine_run_test

#endif  // IMCE_ENGINE_RUN_TESTS_RUN_TEST_UTIL_H_
