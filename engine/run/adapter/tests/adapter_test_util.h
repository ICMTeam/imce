// SPDX-License-Identifier: Apache-2.0
// Helpers of the adapter tests: repository JSON files (benchmark A, the
// frozen rule), the method cards of catalog/methods/ode, test clocks, an
// event recorder, solves made here with Solve() of solvers.ode and the
// field-by-field comparison of two results of RunOde().
#ifndef IMCE_ENGINE_RUN_ADAPTER_TESTS_ADAPTER_TEST_UTIL_H_
#define IMCE_ENGINE_RUN_ADAPTER_TESTS_ADAPTER_TEST_UTIL_H_

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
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
#include "imce/engine/run/adapter.h"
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
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce::internal_engine_run_adapter_test {

inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_ADAPTER_REPOSITORY) / relative;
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

inline const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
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

// The method cards of catalog/methods/ode, sorted by id.
inline std::vector<MethodCard> OdeCards() {
  Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(Repository("catalog/methods/ode"));
  EXPECT_TRUE(cards.ok()) << cards.status().message();
  return cards.ok() ? std::move(cards).value() : std::vector<MethodCard>();
}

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

// The ladder of ode_rule.json: N = base 2^k, k = 0..k_max.
inline std::vector<std::uint64_t> Ladder() {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& ladder = Member(rule, "ladder");
  const auto base = static_cast<std::uint64_t>(Integer(Member(ladder, "base")));
  const auto k_max = Integer(Member(ladder, "k_max"));
  std::vector<std::uint64_t> steps;
  for (std::int64_t k = 0; k <= k_max; ++k) {
    steps.push_back(base << static_cast<std::uint64_t>(k));
  }
  return steps;
}

// N': the smallest ladder value above N whose scaled estimate is within the
// tolerance; 0 if none.
inline std::uint64_t RetryStepsHere(const std::vector<std::uint64_t>& ladder,
                                    std::uint64_t n, std::uint64_t order,
                                    double estimate, double tolerance) {
  for (const std::uint64_t next : ladder) {
    const double scaled =
        estimate * std::pow(static_cast<double>(n) / static_cast<double>(next),
                            static_cast<double>(order));
    if (next > n && scaled <= tolerance) {
      return next;
    }
  }
  return 0;
}

// A value of an enumeration outside its enumerators.
template <typename Enum>
Enum OutOfRange(int value) {
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<Enum>(value);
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

  std::int64_t readings() const { return now_.load() / tick_; }

 private:
  std::int64_t tick_;
  mutable std::atomic<std::int64_t> now_{0};
};

inline constexpr Nanoseconds kTick{1000000};  // 1 ms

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
  OdeStepObserver observer() { return {&WorkClock::Notify, this}; }
};

inline constexpr Nanoseconds kPerStep{1000};  // 1 us per step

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

inline std::vector<RunEventKind> KindsOf(const std::vector<RunEvent>& events) {
  std::vector<RunEventKind> kinds;
  kinds.reserve(events.size());
  for (const RunEvent& event : events) {
    kinds.push_back(event.kind);
  }
  return kinds;
}

inline bool SameEvent(const RunEvent& a, const RunEvent& b) {
  return a.sequence == b.sequence && a.kind == b.kind &&
         a.attempt == b.attempt && a.elapsed == b.elapsed &&
         a.steps == b.steps && a.state == b.state && a.outcome == b.outcome &&
         a.reason == b.reason;
}

inline void ExpectSameEvents(const std::vector<RunEvent>& a,
                             const std::vector<RunEvent>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_TRUE(SameEvent(a[i], b[i])) << "event " << i;
  }
}

// Bitwise equality of two doubles (NaN payloads included).
inline bool SameBits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

inline bool SameBits(const std::optional<double>& a,
                     const std::optional<double>& b) {
  return a.has_value() == b.has_value() && (!a.has_value() || SameBits(*a, *b));
}

inline bool SameBits(const std::vector<double>& a,
                     const std::vector<double>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!SameBits(a[i], b[i])) {
      return false;
    }
  }
  return true;
}

inline void ExpectSameWork(const OdeWorkCounts& a, const OdeWorkCounts& b) {
  EXPECT_EQ(a.steps, b.steps);
  EXPECT_EQ(a.rhs_evaluations, b.rhs_evaluations);
  EXPECT_EQ(a.jacobian_evaluations, b.jacobian_evaluations);
  EXPECT_EQ(a.nonlinear_solves, b.nonlinear_solves);
  EXPECT_EQ(a.newton_iterations, b.newton_iterations);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
}

inline void ExpectSameWork(const std::optional<OdeWorkCounts>& a,
                           const std::optional<OdeWorkCounts>& b) {
  ASSERT_EQ(a.has_value(), b.has_value());
  if (a.has_value() && b.has_value()) {
    ExpectSameWork(*a, *b);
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

inline void ExpectSameAssessment(const ErrorAssessment& a,
                                 const ErrorAssessment& b) {
  EXPECT_EQ(a.available(), b.available());
  EXPECT_EQ(a.reason(), b.reason());
  EXPECT_TRUE(SameBits(a.estimate(), b.estimate()));
  EXPECT_TRUE(SameBits(a.difference(), b.difference()));
}

inline void ExpectSameStatus(const Status& a, const Status& b) {
  EXPECT_EQ(a.code(), b.code());
  EXPECT_EQ(a.message(), b.message());
  EXPECT_EQ(a.provider(), b.provider());
  EXPECT_EQ(a.native_code(), b.native_code());
}

inline void ExpectSameVerdict(const Verdict& a, const Verdict& b) {
  EXPECT_EQ(a.outcome, b.outcome);
  EXPECT_EQ(a.reason, b.reason);
}

inline void ExpectSameSelection(const OdeSelection& a, const OdeSelection& b) {
  ASSERT_EQ(a.filter.size(), b.filter.size());
  for (std::size_t i = 0; i < a.filter.size(); ++i) {
    EXPECT_EQ(a.filter[i].card, b.filter[i].card);
    EXPECT_EQ(a.filter[i].reason, b.filter[i].reason);
    EXPECT_EQ(a.filter[i].explanation, b.filter[i].explanation);
    EXPECT_EQ(a.filter[i].first_applicable_steps,
              b.filter[i].first_applicable_steps);
  }
  EXPECT_EQ(a.chosen, b.chosen);
  EXPECT_TRUE(SameBits(a.weights.rhs_evaluations, b.weights.rhs_evaluations));
  EXPECT_TRUE(
      SameBits(a.weights.jacobian_evaluations, b.weights.jacobian_evaluations));
  EXPECT_TRUE(SameBits(a.weights.linear_solves, b.weights.linear_solves));
  EXPECT_EQ(a.weights_source, b.weights_source);
  ASSERT_EQ(a.candidates.size(), b.candidates.size());
  for (std::size_t i = 0; i < a.candidates.size(); ++i) {
    const OdeCandidate& x = a.candidates[i];
    const OdeCandidate& y = b.candidates[i];
    EXPECT_EQ(x.card, y.card);
    EXPECT_EQ(x.card_index, y.card_index);
    EXPECT_EQ(x.estimator, y.estimator);
    EXPECT_EQ(x.coarse_steps, y.coarse_steps);
    EXPECT_TRUE(SameBits(x.step_over_scale, y.step_over_scale));
    EXPECT_EQ(x.regime, y.regime);
    EXPECT_TRUE(SameBits(x.predicted_estimates, y.predicted_estimates));
    ExpectSameWork(x.predicted_work, y.predicted_work);
    EXPECT_TRUE(SameBits(x.weighted_work, y.weighted_work));
    EXPECT_EQ(x.exclusion, y.exclusion);
  }
}

// Every field of two results of RunOde() but peak memory, which is
// measured.
inline void ExpectSameResult(const OdeRunResult& a, const OdeRunResult& b) {
  ASSERT_EQ(a.selection.has_value(), b.selection.has_value());
  if (a.selection.has_value() && b.selection.has_value()) {
    ExpectSameSelection(*a.selection, *b.selection);
  }
  ASSERT_EQ(a.attempts.size(), b.attempts.size());
  for (std::size_t i = 0; i < a.attempts.size(); ++i) {
    SCOPED_TRACE("attempt " + std::to_string(i));
    const OdeAttempt& x = a.attempts[i];
    const OdeAttempt& y = b.attempts[i];
    EXPECT_EQ(x.candidate, y.candidate);
    EXPECT_EQ(x.card, y.card);
    EXPECT_EQ(x.coarse_steps, y.coarse_steps);
    ExpectSameWork(x.coarse_work, y.coarse_work);
    ExpectSameWork(x.fine_work, y.fine_work);
    ExpectSameTimeWork(x.time_work, y.time_work);
    ExpectSameObserveWork(x.observe_work, y.observe_work);
    ExpectSameEstimateWork(x.estimate_work, y.estimate_work);
    ASSERT_EQ(x.estimates.size(), y.estimates.size());
    for (std::size_t t = 0; t < x.estimates.size(); ++t) {
      ExpectSameAssessment(x.estimates[t].assessment,
                           y.estimates[t].assessment);
    }
    ExpectSameStatus(x.solve_status, y.solve_status);
    EXPECT_TRUE(SameBits(x.endpoint, y.endpoint));
    EXPECT_TRUE(SameBits(x.samples, y.samples));
    EXPECT_EQ(x.time, y.time);
  }
  EXPECT_EQ(a.retry, b.retry);
  EXPECT_EQ(a.retry_predicted_time, b.retry_predicted_time);
  ASSERT_EQ(a.first_verdict.has_value(), b.first_verdict.has_value());
  if (a.first_verdict.has_value() && b.first_verdict.has_value()) {
    ExpectSameVerdict(*a.first_verdict, *b.first_verdict);
  }
  ExpectSameEvents(a.events, b.events);
  EXPECT_EQ(a.state, b.state);
  ASSERT_EQ(a.evidence.size(), b.evidence.size());
  for (std::size_t i = 0; i < a.evidence.size(); ++i) {
    const QoiEvidence& x = a.evidence[i];
    const QoiEvidence& y = b.evidence[i];
    EXPECT_TRUE(SameBits(x.tolerance, y.tolerance));
    EXPECT_EQ(x.evidence_class, y.evidence_class);
    EXPECT_EQ(x.applicable, y.applicable);
    EXPECT_TRUE(SameBits(x.estimate, y.estimate));
  }
  ASSERT_EQ(a.qoi_verdicts.size(), b.qoi_verdicts.size());
  for (std::size_t i = 0; i < a.qoi_verdicts.size(); ++i) {
    EXPECT_EQ(a.qoi_verdicts[i].finding, b.qoi_verdicts[i].finding);
    EXPECT_EQ(a.qoi_verdicts[i].met, b.qoi_verdicts[i].met);
  }
  ExpectSameVerdict(a.verdict, b.verdict);
  const RunCharges& x = a.charges;
  const RunCharges& y = b.charges;
  for (std::size_t p = 0; p < kRunPhases; ++p) {
    EXPECT_EQ(x.phase_time[p], y.phase_time[p]) << "phase " << p;
  }
  EXPECT_EQ(x.wall_time, y.wall_time);
  ExpectSameTimeWork(x.time_work, y.time_work);
  ExpectSameObserveWork(x.observe_work, y.observe_work);
  ExpectSameWork(x.solve_work, y.solve_work);
  ExpectSameEstimateWork(x.estimate_work, y.estimate_work);
  EXPECT_TRUE(SameBits(x.weighted_work, y.weighted_work));
}

// Every field of two results of RunFamily() but peak memory.
inline void ExpectSameFamilyResult(const FamilyRunResult& a,
                                   const FamilyRunResult& b) {
  EXPECT_EQ(a.basis, b.basis);
  ASSERT_EQ(a.selection.has_value(), b.selection.has_value());
  if (a.selection.has_value() && b.selection.has_value()) {
    EXPECT_EQ(a.selection->chosen, b.selection->chosen);
    ASSERT_EQ(a.selection->candidates.size(), b.selection->candidates.size());
    for (std::size_t i = 0; i < a.selection->candidates.size(); ++i) {
      const FamilyCandidate& x = a.selection->candidates[i];
      const FamilyCandidate& y = b.selection->candidates[i];
      EXPECT_EQ(x.name, y.name);
      EXPECT_EQ(x.steps, y.steps);
      EXPECT_EQ(x.predicted, y.predicted);
      EXPECT_EQ(x.admissible, y.admissible);
      EXPECT_EQ(x.evidence_class, y.evidence_class);
      ASSERT_EQ(x.levels.size(), y.levels.size());
      for (std::size_t l = 0; l < x.levels.size(); ++l) {
        EXPECT_EQ(x.levels[l].steps, y.levels[l].steps);
        EXPECT_TRUE(
            SameBits(x.levels[l].predicted_work, y.levels[l].predicted_work));
      }
    }
  }
  ASSERT_EQ(a.attempts.size(), b.attempts.size());
  for (std::size_t i = 0; i < a.attempts.size(); ++i) {
    SCOPED_TRACE("attempt " + std::to_string(i));
    const FamilyAttempt& x = a.attempts[i];
    const FamilyAttempt& y = b.attempts[i];
    EXPECT_EQ(x.candidate, y.candidate);
    EXPECT_EQ(x.solve_work.counts, y.solve_work.counts);
    EXPECT_EQ(x.estimate_work.counts, y.estimate_work.counts);
    ASSERT_EQ(x.estimates.size(), y.estimates.size());
    for (std::size_t t = 0; t < x.estimates.size(); ++t) {
      ExpectSameAssessment(x.estimates[t], y.estimates[t]);
    }
    ExpectSameStatus(x.solve_status, y.solve_status);
    EXPECT_EQ(x.time, y.time);
    EXPECT_EQ(x.refinement, y.refinement);
    ASSERT_EQ(x.verdict.has_value(), y.verdict.has_value());
    if (x.verdict.has_value() && y.verdict.has_value()) {
      ExpectSameVerdict(*x.verdict, *y.verdict);
    }
    EXPECT_EQ(x.refinement_predicted_time, y.refinement_predicted_time);
  }
  ExpectSameEvents(a.events, b.events);
  EXPECT_EQ(a.state, b.state);
  ASSERT_EQ(a.evidence.size(), b.evidence.size());
  for (std::size_t i = 0; i < a.evidence.size(); ++i) {
    EXPECT_TRUE(SameBits(a.evidence[i].tolerance, b.evidence[i].tolerance));
    EXPECT_EQ(a.evidence[i].evidence_class, b.evidence[i].evidence_class);
    EXPECT_EQ(a.evidence[i].applicable, b.evidence[i].applicable);
    EXPECT_TRUE(SameBits(a.evidence[i].estimate, b.evidence[i].estimate));
  }
  ASSERT_EQ(a.qoi_verdicts.size(), b.qoi_verdicts.size());
  for (std::size_t i = 0; i < a.qoi_verdicts.size(); ++i) {
    EXPECT_EQ(a.qoi_verdicts[i].finding, b.qoi_verdicts[i].finding);
    EXPECT_EQ(a.qoi_verdicts[i].met, b.qoi_verdicts[i].met);
  }
  ExpectSameVerdict(a.verdict, b.verdict);
  EXPECT_EQ(a.charges.phase_time, b.charges.phase_time);
  EXPECT_EQ(a.charges.wall_time, b.charges.wall_time);
  EXPECT_EQ(a.charges.solve_work.counts, b.charges.solve_work.counts);
  EXPECT_EQ(a.charges.estimate_work.counts, b.charges.estimate_work.counts);
  EXPECT_TRUE(SameBits(a.charges.weighted_work, b.charges.weighted_work));
}

// Every field of the values of two lists of OdeFamily attempts.
inline void ExpectSameOdeValues(std::span<const OdeFamilyAttempt> a,
                                std::span<const OdeFamilyAttempt> b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    ExpectSameWork(a[i].coarse_work, b[i].coarse_work);
    ExpectSameWork(a[i].fine_work, b[i].fine_work);
    EXPECT_TRUE(SameBits(a[i].endpoint, b[i].endpoint));
    EXPECT_TRUE(SameBits(a[i].samples, b[i].samples));
  }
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

// A solve made here with Solve() of solvers.ode.
struct Direct {
  bool ok = false;
  double endpoint = 0.0;
  std::vector<double> samples;
  OdeWorkCounts work;
};

inline Direct SolveHere(const RelaxationModel& model, std::string_view card,
                        std::uint64_t steps, std::vector<double> times) {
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
  return run;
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

// The step-doubling estimate of an endpoint target, computed here from two
// solves: s |u_N - u_2N| / (2^p - 1).
inline double EndpointEstimateHere(const MethodCard& card, const Direct& coarse,
                                   const Direct& fine) {
  return SafetyOf(card) * std::abs(coarse.endpoint - fine.endpoint) /
         (std::pow(2.0, static_cast<double>(card.order)) - 1.0);
}

}  // namespace imce::internal_engine_run_adapter_test

#endif  // IMCE_ENGINE_RUN_ADAPTER_TESTS_ADAPTER_TEST_UTIL_H_
