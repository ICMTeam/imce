// SPDX-License-Identifier: Apache-2.0
#include "imce/engine/run/run.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "imce/foundation/metering/work.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {
namespace internal_engine_run {
namespace {

constexpr std::string_view kSchemaVersion = "0.1.0";

constexpr RunEventKind kKinds[] = {
    RunEventKind::kRequestStarted, RunEventKind::kSelected,
    RunEventKind::kAttemptStarted, RunEventKind::kSolved,
    RunEventKind::kEstimated,      RunEventKind::kRetryScheduled,
    RunEventKind::kStopped,        RunEventKind::kAssessed,
};

constexpr std::string_view kFields[] = {
    "sequence", "kind",  "attempt", "elapsed_ns",
    "steps",    "state", "outcome", "reason",
};

constexpr RunPhase kPhases[] = {
    RunPhase::kSelection, RunPhase::kEstimation, RunPhase::kSolve,
    RunPhase::kControl,   RunPhase::kAssessment,
};

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.run: out of memory");
}

// What stopped the request at a safe point.
enum class Stop : std::uint8_t { kNone, kCancelled, kBudget };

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

Status AddWork(OdeWorkCounts& sum, const OdeWorkCounts& more) {
  for (const auto& [to, from] :
       {std::pair{&sum.steps, more.steps},
        std::pair{&sum.rhs_evaluations, more.rhs_evaluations},
        std::pair{&sum.jacobian_evaluations, more.jacobian_evaluations},
        std::pair{&sum.nonlinear_solves, more.nonlinear_solves},
        std::pair{&sum.newton_iterations, more.newton_iterations},
        std::pair{&sum.linear_solves, more.linear_solves}}) {
    if (Status status = AddCount(*to, from); !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

Status AddEstimateWork(EstimateWork& sum, const EstimateWork& more) {
  for (const auto& [to, from] :
       {std::pair{&sum.observations, more.observations},
        std::pair{&sum.observed_values, more.observed_values},
        std::pair{&sum.assessments, more.assessments},
        std::pair{&sum.unavailable, more.unavailable}}) {
    if (Status status = AddCount(*to, from); !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

// The work of one solve, as counted by solvers.ode.
OdeWorkCounts WorkOf(const OdeSolution& solution) {
  const TimeWork& time = solution.time_work;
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

// The budget's wall time in nanoseconds, the largest value if it does not
// fit.
Nanoseconds LimitOf(double seconds) {
  const double ns = seconds * 1e9;
  constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
  // 2^63 as a double: every smaller double converts.
  if (!(ns < 9223372036854775808.0)) {
    return Nanoseconds(kMax);
  }
  return Nanoseconds(static_cast<std::int64_t>(std::ceil(ns)));
}

double Seconds(Nanoseconds time) {
  return static_cast<double>(time.count()) / 1e9;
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

// One request in progress.
class Runner {
 public:
  Runner(std::span<const MethodCard> cards, const OdeRunRequest& request,
         const RunControl& control, OdeRunResult& result)
      : cards_(cards),
        request_(request),
        clock_(control.clock != nullptr ? *control.clock : SteadyClock()),
        cancellation_(control.cancellation),
        sink_(control.sink),
        result_(result),
        limit_(LimitOf(request.budget.wall_time_seconds)) {}

  Status Run();

 private:
  // Publishes an event: reads the clock once, charges the interval since
  // the previous event to `phase` and hands a copy to the sink.
  Status Publish(RunEventKind kind, RunPhase phase, std::uint64_t steps = 0);
  // At a safe point: what stops the request, if anything.
  [[nodiscard]] Stop Check() const;
  // Ends a stopped request: `stopped`, then the assessment.
  Status StopAndAssess(Stop stop);
  Status Attempt(std::size_t candidate);
  // The observation operator of target `target` in the current attempt.
  Status Observe(std::size_t target, std::int64_t steps,
                 const ObservationView& out);
  Status SolveOnce(bool fine);
  Status Assess(RunState state, Verdict& verdict,
                std::vector<QoiEvidence>& evidence,
                std::vector<QoiVerdict>& verdicts);
  Status Finish(RunState state);
  // The step-doubling request of a candidate (the card's order and safety
  // factor, the stability at both steps).
  [[nodiscard]] StepDoublingRequest EstimateRequestOf(
      const OdeCandidate& candidate) const;
  // Estimates every target of the current attempt from its two solves.
  Status EstimateTargets(const StepDoublingRequest& estimate,
                         Nanoseconds started);
  // Selection: `selected`, or the end of the request.
  Status Select(bool& go_on);
  // After the first attempt: the retry decision and the retry.
  Status RetryOrFinish();
  [[nodiscard]] std::optional<std::uint64_t> RetrySteps(
      const OdeAttempt& first) const;
  [[nodiscard]] std::optional<std::size_t> CandidateOf(
      std::size_t card_index, std::uint64_t steps) const;

  std::span<const MethodCard> cards_;
  const OdeRunRequest& request_;
  const Clock& clock_;
  const RunCancellation* cancellation_;
  RunEventSink sink_;
  OdeRunResult& result_;
  Nanoseconds limit_;
  Nanoseconds start_{0};
  Nanoseconds last_{0};
  std::uint32_t attempt_index_ = 0;
  // The selection, once made (the object in result_.selection).
  const OdeSelection* selection_ = nullptr;
  // The method of the current attempt.
  OdeMethod method_ = OdeMethod::kForwardEuler;
  std::vector<double> times_;
  // The current attempt's two solutions.
  bool coarse_done_ = false;
  bool fine_done_ = false;
  double coarse_endpoint_ = 0.0;
  double fine_endpoint_ = 0.0;
  std::vector<double> coarse_samples_;
  Stop stopped_ = Stop::kNone;
  bool solve_failed_ = false;
};

Status Runner::Publish(RunEventKind kind, RunPhase phase, std::uint64_t steps) {
  const Nanoseconds now = clock_.Now();
  RunEvent event;
  event.sequence = result_.events.size();
  event.kind = kind;
  event.attempt = attempt_index_;
  event.steps = steps;
  if (kind == RunEventKind::kRequestStarted) {
    start_ = now;
  }
  if (now < start_) {
    return Status(ErrorCode::kInternal, "engine.run: the clock went back");
  }
  // now >= start_: the difference overflows only if start_ < 0 <= now.
  if (start_.count() < 0 &&
      now.count() > std::numeric_limits<std::int64_t>::max() + start_.count()) {
    return Status(ErrorCode::kOverflow, "engine.run: the time overflows");
  }
  event.elapsed = now - start_;
  if (event.elapsed < last_) {
    return Status(ErrorCode::kInternal, "engine.run: the clock went back");
  }
  const auto index = static_cast<std::size_t>(phase);
  result_.charges.phase_time[index] += event.elapsed - last_;
  last_ = event.elapsed;
  result_.charges.wall_time = event.elapsed;
  if (kind == RunEventKind::kStopped || kind == RunEventKind::kAssessed) {
    event.state = result_.state;
  }
  if (kind == RunEventKind::kAssessed) {
    event.outcome = result_.verdict.outcome;
    event.reason = result_.verdict.reason;
  }
  try {
    result_.events.push_back(event);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  if (sink_.notify != nullptr) {
    const RunEvent copy = event;
    sink_.notify(sink_.data, copy);
  }
  return Status::Ok();
}

Stop Runner::Check() const {
  if (cancellation_ != nullptr && cancellation_->requested()) {
    return Stop::kCancelled;
  }
  if (last_ >= limit_) {
    return Stop::kBudget;
  }
  return Stop::kNone;
}

Status Runner::Assess(RunState state, Verdict& verdict,
                      std::vector<QoiEvidence>& evidence,
                      std::vector<QoiVerdict>& verdicts) {
  const std::size_t targets = request_.targets.size();
  try {
    evidence.assign(targets, QoiEvidence{});
    verdicts.assign(targets, QoiVerdict{});
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  const OdeAttempt* last =
      result_.attempts.empty() ? nullptr : &result_.attempts.back();
  EvidenceClass evidence_class = EvidenceClass::kPosteriorEstimate;
  if (last != nullptr && selection_ != nullptr) {
    const OdeCandidate& candidate = selection_->candidates[last->candidate];
    for (const CardEstimator& estimator :
         cards_[candidate.card_index].estimators) {
      if (SelectionEstimatorOf(estimator.id) == candidate.estimator) {
        evidence_class = ClassOf(estimator.evidence_class);
        break;
      }
    }
  }
  for (std::size_t i = 0; i < targets; ++i) {
    QoiEvidence& qoi = evidence[i];
    qoi.tolerance = request_.targets[i].tolerance;
    qoi.evidence_class = evidence_class;
    if (state == RunState::kCompleted && last != nullptr &&
        last->estimates.size() == targets) {
      const ErrorAssessment& assessment = last->estimates[i].assessment;
      qoi.applicable = assessment.available();
      qoi.estimate = assessment.estimate();
    }
  }
  const Result<ByteAmount> peak = PeakHostMemory();
  if (!peak.ok()) {
    return peak.status();
  }
  result_.charges.peak_memory = *peak;
  AssessmentInput input;
  input.mode = request_.mode;
  input.state = state;
  input.budget = request_.budget;
  input.measured.wall_time_seconds = Seconds(last_);
  input.measured.peak_memory_bytes = peak->bytes();
  input.qois = evidence;
  return imce::Assess(input, verdicts, verdict);
}

Status Runner::Finish(RunState state) {
  result_.state = state;
  Status status =
      Assess(state, result_.verdict, result_.evidence, result_.qoi_verdicts);
  if (!status.ok()) {
    // The memory could not be measured or the input is refused: a defect.
    result_.state = RunState::kInternalError;
    status = Assess(RunState::kInternalError, result_.verdict, result_.evidence,
                    result_.qoi_verdicts);
    if (!status.ok()) {
      result_.verdict =
          Verdict{Outcome::kFailed, FailureReason::kInternalError};
    }
  }
  result_.charges.weighted_work =
      WeightedWork(result_.charges.solve_work, OdeWorkWeights());
  return Publish(RunEventKind::kAssessed, RunPhase::kAssessment);
}

Status Runner::StopAndAssess(Stop stop) {
  const RunState state = stop == Stop::kCancelled ? RunState::kCancelled
                                                  : RunState::kStoppedByBudget;
  result_.state = state;
  if (Status status = Publish(RunEventKind::kStopped, RunPhase::kControl);
      !status.ok()) {
    return status;
  }
  return Finish(state);
}

Status Runner::SolveOnce(bool fine) {
  OdeAttempt& attempt = result_.attempts.back();
  const std::uint64_t steps =
      fine ? 2 * attempt.coarse_steps : attempt.coarse_steps;
  RelaxationModel model = request_.model;
  OdeStrategy strategy;
  strategy.method = method_;
  strategy.steps = static_cast<std::int64_t>(steps);
  OdeContext context;
  OdeSolution solution;
  std::vector<double> samples;
  try {
    samples.assign(times_.size(), 0.0);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  if (!times_.empty()) {
    Result<ArrayView<double, 1>> times = ViewOf(times_);
    Result<ArrayView<double, 1>> out = ViewOf(samples);
    if (!times.ok() || !out.ok()) {
      return times.ok() ? out.status() : times.status();
    }
    context.sample_times = *times;
    solution.samples = *out;
  }
  Status status = Solve(model, strategy, context, solution);
  if (!status.ok()) {
    attempt.solve_status = status;
    solve_failed_ = true;
    return status;
  }
  const OdeWorkCounts work = WorkOf(solution);
  if (Status added = AddWork(result_.charges.solve_work, work); !added.ok()) {
    return added;
  }
  if (fine) {
    attempt.fine_work = work;
    attempt.endpoint = solution.endpoint;
    fine_endpoint_ = solution.endpoint;
    attempt.samples = std::move(samples);
    fine_done_ = true;
    return Publish(RunEventKind::kSolved, RunPhase::kSolve, steps);
  }
  attempt.coarse_work = work;
  coarse_endpoint_ = solution.endpoint;
  coarse_samples_ = std::move(samples);
  coarse_done_ = true;
  if (Status published =
          Publish(RunEventKind::kSolved, RunPhase::kEstimation, steps);
      !published.ok()) {
    return published;
  }
  // A safe point: the solve with 2N steps has not started.
  stopped_ = Check();
  if (stopped_ != Stop::kNone) {
    return Status(ErrorCode::kInvalidState, "engine.run: stopped");
  }
  return Status::Ok();
}

Status Runner::Observe(std::size_t target, std::int64_t steps,
                       const ObservationView& out) {
  const OdeAttempt& attempt = result_.attempts.back();
  const bool fine = static_cast<std::uint64_t>(steps) != attempt.coarse_steps;
  if (!(fine ? fine_done_ : coarse_done_)) {
    if (Status status = SolveOnce(fine); !status.ok()) {
      return status;
    }
  }
  const OdeAttempt& done = result_.attempts.back();
  if (request_.targets[target].qoi == SelectQoi::kEndpoint) {
    out(0) = fine ? fine_endpoint_ : coarse_endpoint_;
    return Status::Ok();
  }
  const std::vector<double>& values = fine ? done.samples : coarse_samples_;
  for (std::size_t i = 0; i < values.size(); ++i) {
    out(static_cast<index_t>(i)) = values[i];
  }
  return Status::Ok();
}

StepDoublingRequest Runner::EstimateRequestOf(
    const OdeCandidate& candidate) const {
  const MethodCard& card = cards_[candidate.card_index];
  StepDoublingRequest estimate;
  for (const CardEstimator& estimator : card.estimators) {
    if (SelectionEstimatorOf(estimator.id) == candidate.estimator) {
      estimate.safety = estimator.safety_factor;
      break;
    }
  }
  const double length = request_.model.end - request_.model.start;
  const auto n = static_cast<double>(candidate.coarse_steps);
  estimate.order = static_cast<int>(card.order);
  estimate.coarse_steps = static_cast<std::int64_t>(candidate.coarse_steps);
  estimate.coarse_stable =
      IsStableStep(method_, length / n, request_.model.epsilon);
  estimate.fine_stable =
      IsStableStep(method_, length / (2.0 * n), request_.model.epsilon);
  return estimate;
}

Status Runner::EstimateTargets(const StepDoublingRequest& estimate,
                               Nanoseconds started) {
  OdeAttempt& attempt = result_.attempts.back();
  std::vector<TargetEstimate> estimates;
  try {
    estimates.reserve(request_.targets.size());
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  for (std::size_t t = 0; t < request_.targets.size(); ++t) {
    const extent_t values = request_.targets[t].qoi == SelectQoi::kEndpoint
                                ? extent_t{1}
                                : static_cast<extent_t>(times_.size());
    Result<EstimateWorkspace> workspace = CreateEstimateWorkspace(values);
    if (!workspace.ok()) {
      return workspace.status();
    }
    auto observe = [this, t](std::int64_t steps,
                             const ObservationView& out) noexcept -> Status {
      return Observe(t, steps, out);
    };
    TargetEstimate target;
    EstimateWork work;
    Status status = EstimateStepDoubling(estimate, observe, *workspace,
                                         target.assessment, work);
    if (Status added = AddEstimateWork(attempt.estimate_work, work);
        !added.ok()) {
      return added;
    }
    if (Status added = AddEstimateWork(result_.charges.estimate_work, work);
        !added.ok()) {
      return added;
    }
    if (!status.ok()) {
      if (stopped_ != Stop::kNone || solve_failed_) {
        attempt.time = last_ - started;
        return Status::Ok();
      }
      return status;
    }
    estimates.push_back(target);
  }
  attempt.estimates = std::move(estimates);
  if (Status status = Publish(RunEventKind::kEstimated, RunPhase::kEstimation);
      !status.ok()) {
    return status;
  }
  attempt.time = last_ - started;
  return Status::Ok();
}

Status Runner::Attempt(std::size_t candidate_index) {
  const OdeCandidate& candidate = selection_->candidates[candidate_index];
  const std::optional<OdeMethod> method = MethodOf(candidate.card);
  if (!method.has_value()) {
    return Status(ErrorCode::kInternal, "engine.run: a card without a method");
  }
  method_ = *method;
  try {
    OdeAttempt attempt;
    attempt.candidate = candidate_index;
    attempt.card = candidate.card;
    attempt.coarse_steps = candidate.coarse_steps;
    result_.attempts.push_back(std::move(attempt));
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  coarse_done_ = false;
  fine_done_ = false;
  if (Status status = Publish(RunEventKind::kAttemptStarted, RunPhase::kControl,
                              candidate.coarse_steps);
      !status.ok()) {
    return status;
  }
  const Nanoseconds started = last_;
  if (const Stop stop = Check(); stop != Stop::kNone) {
    stopped_ = stop;
    return Status::Ok();
  }
  return EstimateTargets(EstimateRequestOf(candidate), started);
}

std::optional<std::size_t> Runner::CandidateOf(std::size_t card_index,
                                               std::uint64_t steps) const {
  const std::vector<OdeCandidate>& candidates = selection_->candidates;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const OdeCandidate& candidate = candidates[i];
    if (candidate.card_index == card_index && candidate.coarse_steps == steps &&
        candidate.exclusion != SelectExclusion::kUnstable &&
        candidate.exclusion != SelectExclusion::kNotApplicable) {
      return i;
    }
  }
  return std::nullopt;
}

std::optional<std::uint64_t> Runner::RetrySteps(const OdeAttempt& first) const {
  const StepLadder ladder = OdeRuleLadder();
  const OdeCandidate& candidate = selection_->candidates[first.candidate];
  const std::uint64_t order = cards_[candidate.card_index].order;
  bool available = true;
  for (const TargetEstimate& estimate : first.estimates) {
    available = available && estimate.assessment.available();
  }
  for (std::uint64_t k = 0; k <= ladder.k_max; ++k) {
    if (ladder.base > (std::numeric_limits<std::uint64_t>::max() >> k)) {
      break;
    }
    const std::uint64_t steps = ladder.base << k;
    if (steps <= first.coarse_steps) {
      continue;
    }
    if (!available) {
      return steps == 2 * first.coarse_steps ? std::optional(steps)
                                             : std::nullopt;
    }
    const double ratio =
        static_cast<double>(first.coarse_steps) / static_cast<double>(steps);
    const double factor = std::pow(ratio, static_cast<double>(order));
    bool meets = true;
    for (std::size_t t = 0; t < first.estimates.size(); ++t) {
      const double scaled =
          first.estimates[t].assessment.estimate().value_or(0.0) * factor;
      meets = meets && scaled <= request_.targets[t].tolerance;
    }
    if (meets) {
      return steps;
    }
  }
  return std::nullopt;
}

Status Runner::Select(bool& go_on) {
  go_on = false;
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = request_.model.epsilon;
  query.start = request_.model.start;
  query.end = request_.model.end;
  query.initial_value = request_.model.initial_value;
  query.devices = request_.devices;
  query.targets = request_.targets;
  Result<OdeSelection> selection = SelectOde(cards_, query);
  if (!selection.ok()) {
    return selection.status();
  }
  try {
    selection_ = &result_.selection.emplace(std::move(selection).value());
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  if (Status status = Publish(RunEventKind::kSelected, RunPhase::kSelection);
      !status.ok()) {
    return status;
  }
  if (!selection_->chosen.has_value()) {
    return Finish(RunState::kInfeasible);
  }
  if (const Stop stop = Check(); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  go_on = true;
  return Status::Ok();
}

Status Runner::RetryOrFinish() {
  // The first attempt is assessed on the cost so far.
  Verdict first;
  std::vector<QoiEvidence> evidence;
  std::vector<QoiVerdict> verdicts;
  if (Status status = Assess(RunState::kCompleted, first, evidence, verdicts);
      !status.ok()) {
    return Finish(RunState::kInternalError);
  }
  if (first.outcome != Outcome::kTargetMissed &&
      first.outcome != Outcome::kAssessmentUnavailable) {
    return Finish(RunState::kCompleted);
  }
  result_.first_verdict = first;
  const OdeAttempt& done = result_.attempts.front();
  const OdeCandidate& chosen = selection_->candidates[done.candidate];
  const std::optional<std::uint64_t> steps = RetrySteps(done);
  const std::optional<std::size_t> next =
      steps.has_value() ? CandidateOf(chosen.card_index, *steps) : std::nullopt;
  if (!next.has_value()) {
    result_.retry = RetryDecision::kNoCandidate;
    return Finish(RunState::kCompleted);
  }
  // The retry's time, predicted from the first attempt's measured time and
  // the ratio of the predicted weighted work.
  const OdeCandidate& retry = selection_->candidates[*next];
  const double ratio = chosen.weighted_work > 0.0
                           ? retry.weighted_work / chosen.weighted_work
                           : std::numeric_limits<double>::infinity();
  const double predicted =
      std::ceil(static_cast<double>(done.time.count()) * ratio);
  const Nanoseconds remaining = limit_ - last_;
  const bool fits = predicted <= static_cast<double>(remaining.count());
  result_.retry_predicted_time =
      predicted < 9223372036854775808.0
          ? Nanoseconds(static_cast<std::int64_t>(predicted))
          : Nanoseconds(std::numeric_limits<std::int64_t>::max());
  if (!fits) {
    result_.retry = RetryDecision::kOverBudget;
    return Finish(RunState::kCompleted);
  }
  result_.retry = RetryDecision::kRetried;
  attempt_index_ = 1;
  if (Status status = Publish(RunEventKind::kRetryScheduled, RunPhase::kControl,
                              retry.coarse_steps);
      !status.ok()) {
    return status;
  }
  if (const Stop stop = Check(); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  if (Status status = Attempt(*next); !status.ok()) {
    return status;
  }
  if (stopped_ != Stop::kNone) {
    return StopAndAssess(stopped_);
  }
  if (solve_failed_) {
    return Finish(RunState::kSolverFailure);
  }
  return Finish(RunState::kCompleted);
}

Status Runner::Run() {
  for (const SelectTarget& target : request_.targets) {
    if (target.qoi == SelectQoi::kSampledMax) {
      try {
        times_.assign(request_.sample_times.begin(),
                      request_.sample_times.end());
      } catch (const std::bad_alloc&) {
        return OutOfMemory();
      }
      break;
    }
  }
  if (Status status =
          Publish(RunEventKind::kRequestStarted, RunPhase::kSelection);
      !status.ok()) {
    return status;
  }
  if (const Stop stop = Check(); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  bool go_on = false;
  if (Status status = Select(go_on); !status.ok() || !go_on) {
    return status;
  }
  if (Status status = Attempt(*selection_->chosen); !status.ok()) {
    return status;
  }
  if (stopped_ != Stop::kNone) {
    return StopAndAssess(stopped_);
  }
  if (solve_failed_) {
    return Finish(RunState::kSolverFailure);
  }
  return RetryOrFinish();
}

}  // namespace
}  // namespace internal_engine_run

std::string_view RunEventSchemaVersion() noexcept {
  return internal_engine_run::kSchemaVersion;
}

std::span<const RunEventKind> RunEventKinds() noexcept {
  return internal_engine_run::kKinds;
}

std::string_view RunEventKindName(RunEventKind kind) noexcept {
  switch (kind) {
    case RunEventKind::kRequestStarted:
      return "request_started";
    case RunEventKind::kSelected:
      return "selected";
    case RunEventKind::kAttemptStarted:
      return "attempt_started";
    case RunEventKind::kSolved:
      return "solved";
    case RunEventKind::kEstimated:
      return "estimated";
    case RunEventKind::kRetryScheduled:
      return "retry_scheduled";
    case RunEventKind::kStopped:
      return "stopped";
    case RunEventKind::kAssessed:
      return "assessed";
  }
  return {};
}

std::span<const std::string_view> RunEventFields() noexcept {
  return internal_engine_run::kFields;
}

std::span<const RunPhase> RunPhases() noexcept {
  return internal_engine_run::kPhases;
}

std::string_view RunPhaseName(RunPhase phase) noexcept {
  switch (phase) {
    case RunPhase::kSelection:
      return "selection";
    case RunPhase::kEstimation:
      return "estimation";
    case RunPhase::kSolve:
      return "solve";
    case RunPhase::kControl:
      return "control";
    case RunPhase::kAssessment:
      return "assessment";
  }
  return {};
}

Result<OdeRunResult> RunOde(std::span<const MethodCard> cards,
                            const OdeRunRequest& request,
                            const RunControl& control) noexcept {
  const AssessBudget& budget = request.budget;
  if (!std::isfinite(budget.wall_time_seconds) ||
      !(budget.wall_time_seconds > 0.0) || budget.memory_bytes == 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run: the budget must be finite and positive");
  }
  for (const SelectTarget& target : request.targets) {
    if (target.qoi == SelectQoi::kSampledMax && request.sample_times.empty()) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run: a sampled_max target needs observation times");
    }
  }
  try {
    OdeRunResult result;
    internal_engine_run::Runner runner(cards, request, control, result);
    if (Status status = runner.Run(); !status.ok()) {
      return status;
    }
    return result;
  } catch (const std::bad_alloc&) {
    return internal_engine_run::OutOfMemory();
  }
}

}  // namespace imce
