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
#include <string>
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
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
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

constexpr auto kMaxNs = std::numeric_limits<std::int64_t>::max();
// 2^63 as a double: every smaller non-negative double converts to int64.
constexpr double kTwoTo63 = 9223372036854775808.0;

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.run: out of memory");
}

Status Overflow() {
  return Status(ErrorCode::kOverflow, "engine.run: a count would overflow");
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

Status AddObserveWork(ObserveWork& sum, const ObserveWork& more) {
  for (const auto& [to, from] :
       {std::pair{&sum.values_read, more.values_read},
        std::pair{&sum.samples, more.samples},
        std::pair{&sum.calls, more.calls},
        std::pair{&sum.failed_calls, more.failed_calls}}) {
    if (Status status = AddCount(*to, from); !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

// Adds the non-negative counters of kernels.time, refusing an overflow
// with `sum` unchanged.
Status AddTimeWork(TimeWork& sum, const TimeWork& more) {
  TimeWork next = sum;
  AlgebraWork& a = next.algebra;
  const AlgebraWork& b = more.algebra;
  for (const auto& [to, from] :
       {std::pair{&next.rhs_evaluations, more.rhs_evaluations},
        std::pair{&next.jacobian_evaluations, more.jacobian_evaluations},
        std::pair{&next.steps, more.steps},
        std::pair{&next.rejected_steps, more.rejected_steps},
        std::pair{&next.failed_steps, more.failed_steps},
        std::pair{&a.residual_evaluations, b.residual_evaluations},
        std::pair{&a.jacobian_evaluations, b.jacobian_evaluations},
        std::pair{&a.linear_solves, b.linear_solves},
        std::pair{&a.linear_unknowns, b.linear_unknowns},
        std::pair{&a.newton_iterations, b.newton_iterations},
        std::pair{&a.nonlinear_solves, b.nonlinear_solves},
        std::pair{&a.failed_nonlinear_solves, b.failed_nonlinear_solves}}) {
    if (from < 0 || *to < 0 || from > kMaxNs - *to) {
      return Overflow();
    }
    *to += from;
  }
  sum = next;
  return Status::Ok();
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

// A non-negative time in nanoseconds, rounded up, the largest value if it
// does not fit.
Nanoseconds Ceil(double ns) {
  const double up = std::ceil(ns);
  if (!(up < kTwoTo63)) {
    return Nanoseconds(kMaxNs);
  }
  return Nanoseconds(static_cast<std::int64_t>(up));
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
      : caller_cards_(cards),
        request_(request),
        clock_(control.clock != nullptr ? *control.clock : SteadyClock()),
        cancellation_(control.cancellation),
        sink_(control.sink),
        step_observer_(control.step_observer),
        result_(result),
        limit_seconds_(request.budget.wall_time_seconds) {}

  Status Run();

 private:
  // The first reading, the copy of the inputs, then `request_started`.
  Status Start();
  Status CopyInputs();
  // Reads the clock and charges the interval since the previous reading to
  // `phase`.
  Status Read(RunPhase phase);
  // Appends an event at the last reading and hands a copy to the sink.
  Status Emit(RunEventKind kind, std::uint64_t steps);
  Status Publish(RunEventKind kind, RunPhase phase, std::uint64_t steps = 0);
  // At a safe point: what stops the request, if anything; `next` is the
  // predicted time of the solves to come, if there is a measured rate.
  [[nodiscard]] Stop Check(std::optional<Nanoseconds> next) const;
  // Whether `more` after the last reading fits the budget, compared in
  // seconds as Assess() compares the measured wall time.
  [[nodiscard]] bool Fits(Nanoseconds more) const;
  // Measures peak host memory into the charges; false if it cannot.
  bool MeasureMemory();
  // The predicted time of a solve with `steps` steps of `card`, from the
  // measured rate; none before the first solve is measured.
  [[nodiscard]] std::optional<Nanoseconds> Predict(const MethodCard& card,
                                                   std::uint64_t steps) const;
  // The predicted time of the solves with N and 2N steps.
  [[nodiscard]] std::optional<Nanoseconds> PredictPair(
      const MethodCard& card, std::uint64_t coarse_steps) const;
  // Ends a stopped request: `stopped`, then the assessment.
  Status StopAndAssess(Stop stop);
  Status Select(bool& go_on);
  Status Attempt(std::size_t candidate);
  [[nodiscard]] StepDoublingRequest EstimateRequestOf(
      const OdeCandidate& candidate) const;
  Status EstimateTargets(const StepDoublingRequest& estimate,
                         Nanoseconds started);
  // The observation operator of target `target` in the current attempt.
  Status Observe(std::size_t target, std::int64_t steps,
                 const ObservationView& out);
  Status SolveOnce(bool fine);
  Status Charge(OdeAttempt& attempt, const OdeSolution& solution);
  Status Assess(RunState state, Verdict& verdict,
                std::vector<QoiEvidence>& evidence,
                std::vector<QoiVerdict>& verdicts);
  Status Finish(RunState state);
  Status RetryOrFinish();
  [[nodiscard]] std::optional<std::uint64_t> RetrySteps(
      const OdeAttempt& first) const;
  [[nodiscard]] std::optional<std::size_t> CandidateOf(
      std::size_t card_index, std::uint64_t steps) const;

  std::span<const MethodCard> caller_cards_;
  const OdeRunRequest& request_;
  const Clock& clock_;
  const RunCancellation* cancellation_;
  RunEventSink sink_;
  OdeStepObserver step_observer_;
  OdeRunResult& result_;
  double limit_seconds_;
  // The copies of the inputs.
  std::vector<MethodCard> cards_;
  std::vector<std::string> device_names_;
  std::vector<std::string_view> devices_;
  std::vector<SelectTarget> targets_;
  std::vector<double> times_;
  RelaxationModel model_;
  RequestMode mode_ = RequestMode::kNormal;
  AssessBudget budget_;
  // The clock.
  Nanoseconds start_{0};
  Nanoseconds last_{0};
  // The measured rate: the time of the solves so far over their weighted
  // work.
  Nanoseconds solve_time_{0};
  double solve_weight_ = 0.0;
  std::uint32_t attempt_index_ = 0;
  // The selection, once made (the object in result_.selection).
  const OdeSelection* selection_ = nullptr;
  // The current attempt's card and method.
  const MethodCard* card_ = nullptr;
  OdeMethod method_ = OdeMethod::kForwardEuler;
  // The current attempt's two solutions.
  bool coarse_done_ = false;
  bool fine_done_ = false;
  double coarse_endpoint_ = 0.0;
  double fine_endpoint_ = 0.0;
  std::vector<double> coarse_samples_;
  Stop stopped_ = Stop::kNone;
  bool solve_failed_ = false;
};

Status Runner::CopyInputs() {
  try {
    cards_.assign(caller_cards_.begin(), caller_cards_.end());
    device_names_.assign(request_.devices.begin(), request_.devices.end());
    devices_.assign(device_names_.begin(), device_names_.end());
    targets_.assign(request_.targets.begin(), request_.targets.end());
    for (const SelectTarget& target : targets_) {
      if (target.qoi == SelectQoi::kSampledMax) {
        times_.assign(request_.sample_times.begin(),
                      request_.sample_times.end());
        break;
      }
    }
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  model_ = request_.model;
  mode_ = request_.mode;
  budget_ = request_.budget;
  return Status::Ok();
}

Status Runner::Start() {
  start_ = clock_.Now();
  if (Status status = CopyInputs(); !status.ok()) {
    return status;
  }
  return Emit(RunEventKind::kRequestStarted, 0);
}

Status Runner::Read(RunPhase phase) {
  const Nanoseconds now = clock_.Now();
  if (now < start_) {
    return Status(ErrorCode::kInternal, "engine.run: the clock went back");
  }
  // now >= start_: the difference overflows only if start_ < 0 <= now.
  if (start_.count() < 0 && now.count() > kMaxNs + start_.count()) {
    return Status(ErrorCode::kOverflow, "engine.run: the time overflows");
  }
  const Nanoseconds elapsed = now - start_;
  if (elapsed < last_) {
    return Status(ErrorCode::kInternal, "engine.run: the clock went back");
  }
  result_.charges.phase_time[static_cast<std::size_t>(phase)] +=
      elapsed - last_;
  last_ = elapsed;
  result_.charges.wall_time = elapsed;
  return Status::Ok();
}

Status Runner::Emit(RunEventKind kind, std::uint64_t steps) {
  RunEvent event;
  event.sequence = result_.events.size();
  event.kind = kind;
  event.attempt = attempt_index_;
  event.elapsed = last_;
  event.steps = steps;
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

Status Runner::Publish(RunEventKind kind, RunPhase phase, std::uint64_t steps) {
  if (Status status = Read(phase); !status.ok()) {
    return status;
  }
  return Emit(kind, steps);
}

std::optional<Nanoseconds> Runner::Predict(const MethodCard& card,
                                           std::uint64_t steps) const {
  if (!(solve_weight_ > 0.0)) {
    return std::nullopt;
  }
  const Result<OdeWorkCounts> work = PredictOdeWork(card, steps);
  if (!work.ok()) {
    return Nanoseconds(kMaxNs);
  }
  const double weight = WeightedWork(*work, OdeWorkWeights());
  return Ceil(static_cast<double>(solve_time_.count()) * weight /
              solve_weight_);
}

std::optional<Nanoseconds> Runner::PredictPair(
    const MethodCard& card, std::uint64_t coarse_steps) const {
  const std::optional<Nanoseconds> coarse = Predict(card, coarse_steps);
  const std::optional<Nanoseconds> fine = Predict(card, 2 * coarse_steps);
  if (!coarse.has_value() || !fine.has_value()) {
    return std::nullopt;
  }
  if (*coarse > Nanoseconds(kMaxNs) - *fine) {
    return Nanoseconds(kMaxNs);
  }
  return *coarse + *fine;
}

bool Runner::Fits(Nanoseconds more) const {
  if (more > Nanoseconds(kMaxNs) - last_) {
    return false;
  }
  return Seconds(last_ + more) <= limit_seconds_;
}

Stop Runner::Check(std::optional<Nanoseconds> next) const {
  if (cancellation_ != nullptr && cancellation_->requested()) {
    return Stop::kCancelled;
  }
  if (Seconds(last_) >= limit_seconds_) {
    return Stop::kBudget;
  }
  if (next.has_value() && !Fits(*next)) {
    return Stop::kBudget;
  }
  return Stop::kNone;
}

bool Runner::MeasureMemory() {
  const Result<ByteAmount> peak = PeakHostMemory();
  if (!peak.ok()) {
    return false;
  }
  result_.charges.peak_memory = *peak;
  return true;
}

Status Runner::Assess(RunState state, Verdict& verdict,
                      std::vector<QoiEvidence>& evidence,
                      std::vector<QoiVerdict>& verdicts) {
  const std::size_t targets = targets_.size();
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
    qoi.tolerance = targets_[i].tolerance;
    qoi.evidence_class = evidence_class;
    if (state == RunState::kCompleted && last != nullptr &&
        last->estimates.size() == targets) {
      const ErrorAssessment& assessment = last->estimates[i].assessment;
      qoi.applicable = assessment.available();
      qoi.estimate = assessment.estimate();
    }
  }
  AssessmentInput input;
  input.mode = mode_;
  input.state = state;
  input.budget = budget_;
  input.measured.wall_time_seconds = Seconds(last_);
  input.measured.peak_memory_bytes = result_.charges.peak_memory.bytes();
  input.qois = evidence;
  return imce::Assess(input, verdicts, verdict);
}

Status Runner::Finish(RunState state) {
  result_.state = state;
  if (!MeasureMemory()) {
    result_.state = RunState::kInternalError;
  }
  // The reading of `assessed` ends the wall time the verdict judges.
  if (Status status = Read(RunPhase::kAssessment); !status.ok()) {
    return status;
  }
  Status status = Assess(result_.state, result_.verdict, result_.evidence,
                         result_.qoi_verdicts);
  if (!status.ok()) {
    // The input is refused: a defect.
    result_.state = RunState::kInternalError;
    status = Assess(RunState::kInternalError, result_.verdict, result_.evidence,
                    result_.qoi_verdicts);
    if (!status.ok()) {
      result_.verdict =
          Verdict{Outcome::kFailed, FailureReason::kInternalError};
    }
  }
  result_.charges.solve_work = CountsOf(result_.charges.time_work);
  result_.charges.weighted_work =
      WeightedWork(result_.charges.solve_work, OdeWorkWeights());
  return Emit(RunEventKind::kAssessed, 0);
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

Status Runner::Charge(OdeAttempt& attempt, const OdeSolution& solution) {
  for (TimeWork* sum : {&attempt.time_work, &result_.charges.time_work}) {
    if (Status status = AddTimeWork(*sum, solution.time_work); !status.ok()) {
      return status;
    }
  }
  for (ObserveWork* sum :
       {&attempt.observe_work, &result_.charges.observe_work}) {
    if (Status status = AddObserveWork(*sum, solution.observe_work);
        !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

Status Runner::SolveOnce(bool fine) {
  OdeAttempt& attempt = result_.attempts.back();
  const std::uint64_t steps =
      fine ? 2 * attempt.coarse_steps : attempt.coarse_steps;
  const Nanoseconds before = last_;
  OdeStrategy strategy;
  strategy.method = method_;
  strategy.steps = static_cast<std::int64_t>(steps);
  OdeContext context;
  context.observer = step_observer_;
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
  Status solved = Solve(model_, strategy, context, solution);
  if (Status charged = Charge(attempt, solution); !charged.ok()) {
    return charged;
  }
  if (!solved.ok()) {
    attempt.solve_status = solved;
    solve_failed_ = true;
    return solved;
  }
  const OdeWorkCounts work = CountsOf(solution.time_work);
  solve_weight_ += WeightedWork(work, OdeWorkWeights());
  if (fine) {
    attempt.fine_work = work;
    attempt.endpoint = solution.endpoint;
    attempt.samples = std::move(samples);
    fine_endpoint_ = solution.endpoint;
    fine_done_ = true;
  } else {
    attempt.coarse_work = work;
    coarse_endpoint_ = solution.endpoint;
    coarse_samples_ = std::move(samples);
    coarse_done_ = true;
  }
  if (Status published =
          Publish(RunEventKind::kSolved,
                  fine ? RunPhase::kSolve : RunPhase::kEstimation, steps);
      !published.ok()) {
    return published;
  }
  solve_time_ += last_ - before;
  if (fine) {
    return Status::Ok();
  }
  // A safe point: the solve with 2N steps has not started.
  stopped_ = Check(Predict(*card_, 2 * attempt.coarse_steps));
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
  if (targets_[target].qoi == SelectQoi::kEndpoint) {
    out(0) = fine ? fine_endpoint_ : coarse_endpoint_;
    return Status::Ok();
  }
  const OdeAttempt& done = result_.attempts.back();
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
  const double length = model_.end - model_.start;
  const auto n = static_cast<double>(candidate.coarse_steps);
  estimate.order = static_cast<int>(card.order);
  estimate.coarse_steps = static_cast<std::int64_t>(candidate.coarse_steps);
  estimate.coarse_stable = IsStableStep(method_, length / n, model_.epsilon);
  estimate.fine_stable =
      IsStableStep(method_, length / (2.0 * n), model_.epsilon);
  return estimate;
}

Status Runner::EstimateTargets(const StepDoublingRequest& estimate,
                               Nanoseconds started) {
  OdeAttempt& attempt = result_.attempts.back();
  std::vector<TargetEstimate> estimates;
  try {
    estimates.reserve(targets_.size());
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  for (std::size_t t = 0; t < targets_.size(); ++t) {
    const extent_t values = targets_[t].qoi == SelectQoi::kEndpoint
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
  card_ = &cards_[candidate.card_index];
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
  if (const Stop stop = Check(PredictPair(*card_, candidate.coarse_steps));
      stop != Stop::kNone) {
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
      meets = meets && scaled <= targets_[t].tolerance;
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
  query.epsilon = model_.epsilon;
  query.start = model_.start;
  query.end = model_.end;
  query.initial_value = model_.initial_value;
  query.devices = devices_;
  query.targets = targets_;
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
  if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  if (!selection_->chosen.has_value()) {
    return Finish(RunState::kInfeasible);
  }
  go_on = true;
  return Status::Ok();
}

Status Runner::RetryOrFinish() {
  // The first attempt is assessed on the cost so far, its peak memory
  // included: a budget exceeded there allows no retry.
  if (!MeasureMemory()) {
    return Finish(RunState::kInternalError);
  }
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
  const OdeCandidate& retry = selection_->candidates[*next];
  // Both solves of the first attempt were measured, so there is a rate.
  const Nanoseconds predicted =
      PredictPair(cards_[retry.card_index], retry.coarse_steps)
          .value_or(Nanoseconds(kMaxNs));
  result_.retry_predicted_time = predicted;
  if (Seconds(last_) >= limit_seconds_ || !Fits(predicted)) {
    result_.retry = RetryDecision::kOverBudget;
    return Finish(RunState::kCompleted);
  }
  result_.retry = RetryDecision::kScheduled;
  attempt_index_ = 1;
  if (Status status = Publish(RunEventKind::kRetryScheduled, RunPhase::kControl,
                              retry.coarse_steps);
      !status.ok()) {
    return status;
  }
  if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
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
  if (Status status = Start(); !status.ok()) {
    return status;
  }
  if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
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
