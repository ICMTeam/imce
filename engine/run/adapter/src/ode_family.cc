// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {
namespace internal_engine_run_adapter_ode {
namespace {

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.run.adapter: out of memory");
}

// The counters of the family's FamilyWork, in order.
constexpr std::string_view kCounters[] = {
    "rhs_evaluations",
    "jacobian_evaluations",
    "steps",
    "rejected_steps",
    "failed_steps",
    "algebra.residual_evaluations",
    "algebra.jacobian_evaluations",
    "algebra.linear_solves",
    "algebra.linear_unknowns",
    "algebra.newton_iterations",
    "algebra.nonlinear_solves",
    "algebra.failed_nonlinear_solves",
    "observe.values_read",
    "observe.samples",
    "observe.calls",
    "observe.failed_calls",
    "estimate.observations",
    "estimate.observed_values",
    "estimate.assessments",
    "estimate.unavailable",
};
constexpr std::size_t kCounterCount = std::size(kCounters);
static_assert(kCounterCount <= kFamilyWorkCounters);
constexpr std::size_t kRhs = 0;
constexpr std::size_t kJacobians = 1;
constexpr std::size_t kLinearSolves = 7;
constexpr std::size_t kObserve = 12;
constexpr std::size_t kEstimate = 16;

// The weights: OdeWorkWeights() on the right-hand sides, the Jacobians and
// the linear solves, in the order of WeightedWork(), zero elsewhere.
std::array<double, kCounterCount> MakeWeights() {
  const WorkWeights weights = OdeWorkWeights();
  std::array<double, kCounterCount> made{};
  made[kRhs] = weights.rhs_evaluations;
  made[kJacobians] = weights.jacobian_evaluations;
  made[kLinearSolves] = weights.linear_solves;
  return made;
}

const std::array<double, kCounterCount>& Weights() {
  static const std::array<double, kCounterCount> weights = MakeWeights();
  return weights;
}

Status Overflow() {
  return Status(ErrorCode::kOverflow,
                "engine.run.adapter: a count does not fit FamilyWork");
}

// Converts unsigned counts to the signed counters of FamilyWork; false if
// one exceeds the largest std::int64_t.
bool Signed(std::span<const std::uint64_t> from, std::span<std::int64_t> to) {
  constexpr auto kMax =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  for (std::size_t i = 0; i < from.size(); ++i) {
    if (from[i] > kMax) {
      return false;
    }
    to[i] = static_cast<std::int64_t>(from[i]);
  }
  return true;
}

Result<FamilyWork> Pack(const TimeWork& time, const ObserveWork& observe) {
  FamilyWork work;
  const AlgebraWork& a = time.algebra;
  const std::int64_t counts[] = {time.rhs_evaluations,
                                 time.jacobian_evaluations,
                                 time.steps,
                                 time.rejected_steps,
                                 time.failed_steps,
                                 a.residual_evaluations,
                                 a.jacobian_evaluations,
                                 a.linear_solves,
                                 a.linear_unknowns,
                                 a.newton_iterations,
                                 a.nonlinear_solves,
                                 a.failed_nonlinear_solves};
  for (std::size_t i = 0; i < std::size(counts); ++i) {
    work.counts[i] = counts[i];
  }
  const std::uint64_t observed[] = {observe.values_read, observe.samples,
                                    observe.calls, observe.failed_calls};
  if (!Signed(observed, std::span(work.counts).subspan(kObserve, 4))) {
    return Overflow();
  }
  return work;
}

Result<FamilyWork> PackEstimate(const EstimateWork& estimate) {
  FamilyWork work;
  const std::uint64_t counts[] = {estimate.observations,
                                  estimate.observed_values,
                                  estimate.assessments, estimate.unavailable};
  if (!Signed(counts, std::span(work.counts).subspan(kEstimate, 4))) {
    return Overflow();
  }
  return work;
}

TimeWork TimeOf(const FamilyWork& work) {
  TimeWork time;
  const auto& c = work.counts;
  time.rhs_evaluations = c[0];
  time.jacobian_evaluations = c[1];
  time.steps = c[2];
  time.rejected_steps = c[3];
  time.failed_steps = c[4];
  time.algebra.residual_evaluations = c[5];
  time.algebra.jacobian_evaluations = c[6];
  time.algebra.linear_solves = c[7];
  time.algebra.linear_unknowns = c[8];
  time.algebra.newton_iterations = c[9];
  time.algebra.nonlinear_solves = c[10];
  time.algebra.failed_nonlinear_solves = c[11];
  return time;
}

ObserveWork ObserveOf(const FamilyWork& work) {
  const auto& c = work.counts;
  ObserveWork observe;
  observe.values_read = static_cast<std::uint64_t>(c[kObserve]);
  observe.samples = static_cast<std::uint64_t>(c[kObserve + 1]);
  observe.calls = static_cast<std::uint64_t>(c[kObserve + 2]);
  observe.failed_calls = static_cast<std::uint64_t>(c[kObserve + 3]);
  return observe;
}

EstimateWork EstimateOf(const FamilyWork& work) {
  EstimateWork estimate;
  const auto& c = work.counts;
  estimate.observations = static_cast<std::uint64_t>(c[kEstimate]);
  estimate.observed_values = static_cast<std::uint64_t>(c[kEstimate + 1]);
  estimate.assessments = static_cast<std::uint64_t>(c[kEstimate + 2]);
  estimate.unavailable = static_cast<std::uint64_t>(c[kEstimate + 3]);
  return estimate;
}

// The raw counts the work weights apply to.
OdeWorkCounts CountsOf(const TimeWork& time) {
  OdeWorkCounts work;
  work.steps = static_cast<std::uint64_t>(time.steps);
  work.rhs_evaluations = static_cast<std::uint64_t>(time.rhs_evaluations);
  work.jacobian_evaluations =
      static_cast<std::uint64_t>(time.jacobian_evaluations);
  work.nonlinear_solves =
      static_cast<std::uint64_t>(time.algebra.nonlinear_solves);
  work.newton_iterations =
      static_cast<std::uint64_t>(time.algebra.newton_iterations);
  work.linear_solves = static_cast<std::uint64_t>(time.algebra.linear_solves);
  return work;
}

// The kernels.time method of a card id.
std::optional<OdeMethod> MethodOf(std::string_view card) {
  if (card == "ode.forward_euler") {
    return OdeMethod::kForwardEuler;
  }
  if (card == "ode.backward_euler") {
    return OdeMethod::kBackwardEuler;
  }
  if (card == "ode.heun_euler_21") {
    return OdeMethod::kHeunEuler21;
  }
  return std::nullopt;
}

EvidenceClass ClassOf(std::string_view name) {
  if (name == "Certified bound") {
    return EvidenceClass::kCertifiedBound;
  }
  if (name == "Posterior estimate") {
    return EvidenceClass::kPosteriorEstimate;
  }
  if (name == "Indicator") {
    return EvidenceClass::kIndicator;
  }
  return EvidenceClass::kPrediction;
}

Result<ArrayView<double, 1>> ViewOf(std::vector<double>& values) {
  const Result<Extents<1>> extents =
      MakeExtents(static_cast<extent_t>(values.size()));
  if (!extents.ok()) {
    return extents.status();
  }
  const Result<Layout<1>> layout = MakeLayout(*extents, LayoutLeft{});
  if (!layout.ok()) {
    return layout.status();
  }
  return MakeArrayView(
      View<double>(values.data(), static_cast<index_t>(values.size()),
                   MemorySpace::kHost),
      *layout);
}

// The predicted weighted work of a solve, none if it cannot be predicted.
std::optional<double> PredictedWork(const MethodCard& card,
                                    std::uint64_t steps) {
  const Result<OdeWorkCounts> work = PredictOdeWork(card, steps);
  if (!work.ok()) {
    return std::nullopt;
  }
  return WeightedWork(*work, OdeWorkWeights());
}

// The step-doubling request of a candidate, as RunOde() makes it.
StepDoublingRequest EstimateRequestOf(const MethodCard& card,
                                      const OdeCandidate& candidate,
                                      OdeMethod method,
                                      const RelaxationModel& model) {
  StepDoublingRequest request;
  for (const CardEstimator& estimator : card.estimators) {
    if (SelectionEstimatorOf(estimator.id) == candidate.estimator) {
      request.safety = estimator.safety_factor;
      break;
    }
  }
  const double length = model.end - model.start;
  const auto n = static_cast<double>(candidate.coarse_steps);
  request.order = static_cast<int>(card.order);
  request.coarse_steps = static_cast<std::int64_t>(candidate.coarse_steps);
  request.coarse_stable = IsStableStep(method, length / n, model.epsilon);
  request.fine_stable = IsStableStep(method, length / (2.0 * n), model.epsilon);
  return request;
}

// The retry decision of RunOde() for what followed the first attempt.
RetryDecision RetryOf(FamilyRefinement refinement) {
  switch (refinement) {
    case FamilyRefinement::kScheduled:
      return RetryDecision::kScheduled;
    case FamilyRefinement::kNoCandidate:
      return RetryDecision::kNoCandidate;
    case FamilyRefinement::kOverBudget:
      return RetryDecision::kOverBudget;
    case FamilyRefinement::kNotNeeded:
    case FamilyRefinement::kLimit:
      break;
  }
  return RetryDecision::kNotNeeded;
}

}  // namespace
}  // namespace internal_engine_run_adapter_ode

// The copies of the inputs and the solutions of the current attempt.
struct OdeFamily::State {
  std::vector<MethodCard> cards;
  std::vector<std::string> device_names;
  std::vector<std::string_view> devices;
  std::vector<SelectTarget> targets;
  std::vector<double> tolerances;
  std::vector<double> times;
  RelaxationModel model;
  OdeStepObserver step_observer;
  std::optional<OdeSelection> selection;
  std::vector<OdeFamilyAttempt> attempts;
  // The current attempt's solutions, by level (0: N steps, 1: 2N steps).
  std::array<double, 2> endpoint{};
  std::array<std::vector<double>, 2> samples;
};

OdeFamily::OdeFamily(std::unique_ptr<State> state) noexcept
    : state_(std::move(state)) {}

OdeFamily::~OdeFamily() = default;

Result<std::unique_ptr<OdeFamily>> OdeFamily::Create(
    std::span<const MethodCard> cards, const OdeRunRequest& request,
    const OdeFamilyOptions& options) noexcept {
  for (const SelectTarget& target : request.targets) {
    if (target.qoi == SelectQoi::kSampledMax && request.sample_times.empty()) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run.adapter: a sampled_max target needs "
                    "observation times");
    }
  }
  try {
    auto state = std::make_unique<State>();
    state->cards.assign(cards.begin(), cards.end());
    state->device_names.assign(request.devices.begin(), request.devices.end());
    state->devices.assign(state->device_names.begin(),
                          state->device_names.end());
    state->targets.assign(request.targets.begin(), request.targets.end());
    for (const SelectTarget& target : state->targets) {
      state->tolerances.push_back(target.tolerance);
      if (target.qoi == SelectQoi::kSampledMax && state->times.empty()) {
        state->times.assign(request.sample_times.begin(),
                            request.sample_times.end());
      }
    }
    state->model = request.model;
    state->step_observer = options.step_observer;
    return std::unique_ptr<OdeFamily>(new OdeFamily(std::move(state)));
  } catch (const std::bad_alloc&) {
    return internal_engine_run_adapter_ode::OutOfMemory();
  }
}

FamilyDescriptor OdeFamily::Descriptor() const noexcept {
  namespace internal = internal_engine_run_adapter_ode;
  FamilyDescriptor descriptor;
  descriptor.name = "relaxation_ode";
  descriptor.counters = internal::kCounters;
  descriptor.weights = internal::Weights();
  descriptor.tolerances = state_->tolerances;
  return descriptor;
}

Status OdeFamily::Candidates(FamilySelection& selection) noexcept {
  namespace internal = internal_engine_run_adapter_ode;
  State& s = *state_;
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = s.model.epsilon;
  query.start = s.model.start;
  query.end = s.model.end;
  query.initial_value = s.model.initial_value;
  query.devices = s.devices;
  query.targets = s.targets;
  // A new run: nothing of an earlier one is kept.
  s.selection.reset();
  s.attempts.clear();
  Result<OdeSelection> made = SelectOde(s.cards, query);
  if (!made.ok()) {
    return made.status();
  }
  try {
    const OdeSelection& chosen = s.selection.emplace(std::move(made).value());
    selection.candidates.clear();
    selection.candidates.reserve(chosen.candidates.size());
    for (const OdeCandidate& candidate : chosen.candidates) {
      const MethodCard& card = s.cards[candidate.card_index];
      FamilyCandidate family;
      family.name = candidate.card;
      family.steps = candidate.coarse_steps;
      family.levels = {
          {candidate.coarse_steps,
           internal::PredictedWork(card, candidate.coarse_steps)},
          {2 * candidate.coarse_steps,
           internal::PredictedWork(card, 2 * candidate.coarse_steps)}};
      family.predicted = !candidate.predicted_estimates.empty();
      // Admissible: stable, its estimator applicable, and a method this
      // family can solve with.
      family.admissible =
          candidate.exclusion != SelectExclusion::kUnstable &&
          candidate.exclusion != SelectExclusion::kNotApplicable &&
          internal::MethodOf(candidate.card).has_value();
      family.evidence_class = EvidenceClass::kPosteriorEstimate;
      for (const CardEstimator& estimator : card.estimators) {
        if (SelectionEstimatorOf(estimator.id) == candidate.estimator) {
          family.evidence_class = internal::ClassOf(estimator.evidence_class);
          break;
        }
      }
      selection.candidates.push_back(std::move(family));
    }
    selection.chosen = chosen.chosen;
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
  return Status::Ok();
}

Status OdeFamily::Solve(std::size_t attempt, std::size_t candidate_index,
                        std::size_t level,
                        FamilySolveOutcome& outcome) noexcept {
  namespace internal = internal_engine_run_adapter_ode;
  State& s = *state_;
  if (!s.selection.has_value() ||
      candidate_index >= s.selection->candidates.size() || level > 1 ||
      attempt >= s.attempts.size()) {
    return Status(ErrorCode::kInternal,
                  "engine.run.adapter: a solve outside the attempt");
  }
  const OdeCandidate& candidate = s.selection->candidates[candidate_index];
  const std::optional<OdeMethod> method = internal::MethodOf(candidate.card);
  if (!method.has_value()) {
    return Status(ErrorCode::kInternal,
                  "engine.run.adapter: a card without a method");
  }
  const bool fine = level == 1;
  const std::uint64_t steps =
      fine ? 2 * candidate.coarse_steps : candidate.coarse_steps;
  OdeStrategy strategy;
  strategy.method = *method;
  strategy.steps = static_cast<std::int64_t>(steps);
  OdeContext context;
  context.observer = s.step_observer;
  OdeSolution solution;
  std::vector<double> samples;
  try {
    samples.assign(s.times.size(), 0.0);
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
  if (!s.times.empty()) {
    Result<ArrayView<double, 1>> times = internal::ViewOf(s.times);
    Result<ArrayView<double, 1>> out = internal::ViewOf(samples);
    if (!times.ok() || !out.ok()) {
      return times.ok() ? out.status() : times.status();
    }
    context.sample_times = *times;
    solution.samples = *out;
  }
  outcome.status = imce::Solve(s.model, strategy, context, solution);
  const Result<FamilyWork> packed =
      internal::Pack(solution.time_work, solution.observe_work);
  if (!packed.ok()) {
    return packed.status();
  }
  outcome.work = *packed;
  if (!outcome.status.ok()) {
    return Status::Ok();
  }
  OdeFamilyAttempt& values = s.attempts[attempt];
  s.endpoint[level] = solution.endpoint;
  if (fine) {
    values.fine_work = internal::CountsOf(solution.time_work);
    values.endpoint = solution.endpoint;
    try {
      values.samples = samples;
    } catch (const std::bad_alloc&) {
      return internal::OutOfMemory();
    }
  } else {
    values.coarse_work = internal::CountsOf(solution.time_work);
  }
  s.samples[level] = std::move(samples);
  return Status::Ok();
}

Status OdeFamily::Estimate(std::size_t attempt, std::size_t candidate_index,
                           FamilySolves& solves,
                           std::vector<ErrorAssessment>& estimates,
                           FamilyWork& work) noexcept {
  namespace internal = internal_engine_run_adapter_ode;
  State& s = *state_;
  if (!s.selection.has_value() ||
      candidate_index >= s.selection->candidates.size() ||
      attempt != s.attempts.size()) {
    return Status(ErrorCode::kInternal,
                  "engine.run.adapter: an estimate outside the attempts");
  }
  try {
    s.attempts.emplace_back();
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
  const OdeCandidate& candidate = s.selection->candidates[candidate_index];
  const MethodCard& card = s.cards[candidate.card_index];
  const std::optional<OdeMethod> method = internal::MethodOf(candidate.card);
  if (!method.has_value()) {
    return Status(ErrorCode::kInternal,
                  "engine.run.adapter: a card without a method");
  }
  const StepDoublingRequest request =
      internal::EstimateRequestOf(card, candidate, *method, s.model);
  std::vector<ErrorAssessment> made;
  try {
    made.reserve(s.targets.size());
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
  for (std::size_t t = 0; t < s.targets.size(); ++t) {
    const bool endpoint = s.targets[t].qoi == SelectQoi::kEndpoint;
    const extent_t values =
        endpoint ? extent_t{1} : static_cast<extent_t>(s.times.size());
    Result<EstimateWorkspace> workspace = CreateEstimateWorkspace(values);
    if (!workspace.ok()) {
      return workspace.status();
    }
    auto observe = [&s, &solves, &candidate, endpoint](
                       std::int64_t steps,
                       const ObservationView& out) noexcept -> Status {
      const std::size_t level =
          static_cast<std::uint64_t>(steps) != candidate.coarse_steps ? 1 : 0;
      if (Status status = solves.Require(level); !status.ok()) {
        return status;
      }
      if (endpoint) {
        out(0) = s.endpoint[level];
        return Status::Ok();
      }
      const std::vector<double>& observed = s.samples[level];
      for (std::size_t i = 0; i < observed.size(); ++i) {
        out(static_cast<index_t>(i)) = observed[i];
      }
      return Status::Ok();
    };
    ErrorAssessment assessment;
    EstimateWork estimate_work;
    Status status = EstimateStepDoubling(request, observe, *workspace,
                                         assessment, estimate_work);
    const Result<FamilyWork> packed = internal::PackEstimate(estimate_work);
    if (!packed.ok()) {
      return packed.status();
    }
    if (Status added = AddFamilyWork(work, *packed); !added.ok()) {
      return added;
    }
    if (!status.ok()) {
      return status;
    }
    made.push_back(assessment);
  }
  estimates = std::move(made);
  return Status::Ok();
}

Result<std::optional<std::size_t>> OdeFamily::Refine(
    std::size_t candidate_index,
    std::span<const ErrorAssessment> estimates) noexcept {
  const State& s = *state_;
  if (!s.selection.has_value() ||
      candidate_index >= s.selection->candidates.size() ||
      estimates.size() != s.targets.size()) {
    return Status(ErrorCode::kInternal,
                  "engine.run.adapter: a refinement outside the selection");
  }
  const std::vector<OdeCandidate>& candidates = s.selection->candidates;
  const OdeCandidate& first = candidates[candidate_index];
  const StepLadder ladder = OdeRuleLadder();
  const std::uint64_t order = s.cards[first.card_index].order;
  bool available = true;
  for (const ErrorAssessment& estimate : estimates) {
    available = available && estimate.available();
  }
  std::optional<std::uint64_t> steps;
  for (std::uint64_t k = 0; k <= ladder.k_max; ++k) {
    if (ladder.base > (std::numeric_limits<std::uint64_t>::max() >> k)) {
      break;
    }
    const std::uint64_t next = ladder.base << k;
    if (next <= first.coarse_steps) {
      continue;
    }
    if (!available) {
      if (next == 2 * first.coarse_steps) {
        steps = next;
      }
      break;
    }
    const double ratio =
        static_cast<double>(first.coarse_steps) / static_cast<double>(next);
    const double factor = std::pow(ratio, static_cast<double>(order));
    bool meets = true;
    for (std::size_t t = 0; t < estimates.size(); ++t) {
      const double scaled = estimates[t].estimate().value_or(0.0) * factor;
      meets = meets && scaled <= s.targets[t].tolerance;
    }
    if (meets) {
      steps = next;
      break;
    }
  }
  if (!steps.has_value()) {
    return std::optional<std::size_t>();
  }
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const OdeCandidate& candidate = candidates[i];
    if (candidate.card_index == first.card_index &&
        candidate.coarse_steps == *steps &&
        candidate.exclusion != SelectExclusion::kUnstable &&
        candidate.exclusion != SelectExclusion::kNotApplicable) {
      return std::optional<std::size_t>(i);
    }
  }
  return std::optional<std::size_t>();
}

const std::optional<OdeSelection>& OdeFamily::selection() const noexcept {
  return state_->selection;
}

std::span<const OdeFamilyAttempt> OdeFamily::attempts() const noexcept {
  return state_->attempts;
}

namespace internal_engine_run_adapter_ode {
namespace {

// The result of RunFamily() on `family` as the result of RunOde().
Result<OdeRunResult> ToOdeRunResult(const OdeFamily& family,
                                    const FamilyRunResult& result) {
  namespace internal = internal_engine_run_adapter_ode;
  if (result.basis == FamilyBasis::kNoPrediction ||
      result.attempts.size() > 2) {
    return Status(ErrorCode::kUnsupported,
                  "engine.run.adapter: RunOde() has no such result");
  }
  const std::optional<OdeSelection>& selection = family.selection();
  if (result.selection.has_value() != selection.has_value() ||
      (selection.has_value() &&
       result.selection->candidates.size() != selection->candidates.size()) ||
      family.attempts().size() > result.attempts.size()) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: the result is not the family's");
  }
  for (const FamilyAttempt& attempt : result.attempts) {
    if (!selection.has_value() ||
        attempt.candidate >= selection->candidates.size()) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run.adapter: the result is not the family's");
    }
  }
  // Every attempt was checked to index the family's selection.
  const OdeSelection* made = nullptr;
  if (selection.has_value()) {
    made = &*selection;
  }
  try {
    OdeRunResult out;
    out.selection = selection;
    for (std::size_t i = 0; i < result.attempts.size(); ++i) {
      const FamilyAttempt& from = result.attempts[i];
      const OdeCandidate& candidate = made->candidates[from.candidate];
      OdeAttempt attempt;
      attempt.candidate = from.candidate;
      attempt.card = candidate.card;
      attempt.coarse_steps = candidate.coarse_steps;
      if (i < family.attempts().size()) {
        const OdeFamilyAttempt& values = family.attempts()[i];
        attempt.coarse_work = values.coarse_work;
        attempt.fine_work = values.fine_work;
        attempt.endpoint = values.endpoint;
        attempt.samples = values.samples;
      }
      attempt.time_work = internal::TimeOf(from.solve_work);
      attempt.observe_work = internal::ObserveOf(from.solve_work);
      attempt.estimate_work = internal::EstimateOf(from.estimate_work);
      for (const ErrorAssessment& estimate : from.estimates) {
        attempt.estimates.push_back(TargetEstimate{estimate});
      }
      attempt.solve_status = from.solve_status;
      attempt.time = from.time;
      out.attempts.push_back(std::move(attempt));
    }
    if (!result.attempts.empty()) {
      const FamilyAttempt& first = result.attempts.front();
      out.retry = internal::RetryOf(first.refinement);
      out.retry_predicted_time = first.refinement_predicted_time;
      out.first_verdict = first.verdict;
    }
    out.events = result.events;
    out.state = result.state;
    out.evidence = result.evidence;
    out.qoi_verdicts = result.qoi_verdicts;
    out.verdict = result.verdict;
    RunCharges& charges = out.charges;
    charges.phase_time = result.charges.phase_time;
    charges.wall_time = result.charges.wall_time;
    charges.time_work = internal::TimeOf(result.charges.solve_work);
    charges.observe_work = internal::ObserveOf(result.charges.solve_work);
    charges.solve_work = internal::CountsOf(charges.time_work);
    charges.estimate_work = internal::EstimateOf(result.charges.estimate_work);
    charges.weighted_work = result.charges.weighted_work;
    charges.peak_memory = result.charges.peak_memory;
    return out;
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
}

}  // namespace
}  // namespace internal_engine_run_adapter_ode

Result<OdeRunResult> RunOdeFamily(std::span<const MethodCard> cards,
                                  const OdeRunRequest& request,
                                  const RunControl& control) noexcept {
  const AssessBudget& budget = request.budget;
  if (!std::isfinite(budget.wall_time_seconds) ||
      !(budget.wall_time_seconds > 0.0) || budget.memory_bytes == 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: the budget must be finite and positive");
  }
  for (const SelectTarget& target : request.targets) {
    if (target.qoi == SelectQoi::kSampledMax && request.sample_times.empty()) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run.adapter: a sampled_max target needs "
                    "observation times");
    }
  }
  const Clock& clock =
      control.clock != nullptr ? *control.clock : SteadyClock();
  // The first reading precedes the copy of the inputs, which is charged to
  // the request as in RunOde().
  FamilyControl family_control;
  family_control.clock = &clock;
  family_control.start = clock.Now();
  family_control.cancellation = control.cancellation;
  family_control.sink = control.sink;
  OdeFamilyOptions options;
  options.step_observer = control.step_observer;
  Result<std::unique_ptr<OdeFamily>> family =
      OdeFamily::Create(cards, request, options);
  if (!family.ok()) {
    return family.status();
  }
  FamilyRequest run;
  run.mode = request.mode;
  run.budget = budget;
  const Result<FamilyRunResult> result =
      RunFamily(**family, run, family_control);
  if (!result.ok()) {
    return result.status();
  }
  return internal_engine_run_adapter_ode::ToOdeRunResult(**family, *result);
}

}  // namespace imce
