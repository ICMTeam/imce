// SPDX-License-Identifier: Apache-2.0
#include "imce/engine/run/adapter.h"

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
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {
namespace internal_engine_run_adapter {
namespace {

constexpr auto kMaxNs = std::numeric_limits<std::int64_t>::max();
// 2^63 as a double: every smaller non-negative double converts to int64.
constexpr double kTwoTo63 = 9223372036854775808.0;

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.run.adapter: out of memory");
}

Status Broken(std::string_view what) {
  return Status(ErrorCode::kInternal, what);
}

// What stopped the request at a safe point.
enum class Stop : std::uint8_t { kNone, kCancelled, kBudget };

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

Status CheckRequest(const FamilyRequest& request) {
  const AssessBudget& budget = request.budget;
  if (!std::isfinite(budget.wall_time_seconds) ||
      !(budget.wall_time_seconds > 0.0) || budget.memory_bytes == 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: the budget must be finite and positive");
  }
  if (request.refinement_limit < 1 ||
      request.refinement_limit > kFamilyRefinementLimit) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: the refinement limit is outside 1..64");
  }
  return Status::Ok();
}

Status CheckWork(const FamilyDescriptor& descriptor) {
  if (descriptor.counters.size() > kFamilyWorkCounters ||
      descriptor.weights.size() != descriptor.counters.size()) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: the counters and weights do not match");
  }
  for (const double weight : descriptor.weights) {
    if (!std::isfinite(weight) || weight < 0.0) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run.adapter: a weight is not finite and "
                    "non-negative");
    }
  }
  return Status::Ok();
}

Status CheckTolerances(const FamilyDescriptor& descriptor) {
  if (descriptor.tolerances.empty()) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.run.adapter: there is no target");
  }
  for (const double tolerance : descriptor.tolerances) {
    if (!std::isfinite(tolerance) || !(tolerance > 0.0)) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.run.adapter: a tolerance is not finite and "
                    "positive");
    }
  }
  return Status::Ok();
}

// One request in progress.
class Runner final : public FamilySolves {
 public:
  Runner(SolverFamily& family, const FamilyRequest& request,
         const FamilyControl& control, FamilyRunResult& result)
      : family_(family),
        caller_request_(request),
        clock_(control.clock != nullptr ? *control.clock : SteadyClock()),
        given_start_(control.start),
        cancellation_(control.cancellation),
        sink_(control.sink),
        result_(result) {}
  Runner(const Runner&) = delete;
  Runner& operator=(const Runner&) = delete;
  Runner(Runner&&) = delete;
  Runner& operator=(Runner&&) = delete;
  ~Runner() = default;

  Status Run();
  Status Require(std::size_t level) noexcept override;

 private:
  // The first reading, then the copy of the descriptor's numbers.
  Status Start();
  Status Read(RunPhase phase);
  Status Emit(RunEventKind kind, std::uint64_t steps);
  Status Publish(RunEventKind kind, RunPhase phase, std::uint64_t steps = 0);
  [[nodiscard]] Stop Check(std::optional<Nanoseconds> next) const;
  [[nodiscard]] bool Fits(Nanoseconds more) const;
  bool MeasureMemory();
  [[nodiscard]] std::optional<Nanoseconds> Predict(
      const FamilyLevel& level) const;
  // The predicted time of the levels of `candidate` not yet solved in the
  // current attempt (all of them before it starts).
  [[nodiscard]] std::optional<Nanoseconds> PredictRemaining(
      const FamilyCandidate& candidate) const;
  Status StopAndAssess(Stop stop);
  Status Select(bool& go_on);
  [[nodiscard]] std::optional<std::size_t> FallbackStart() const;
  Status CheckCandidate(std::optional<std::size_t> index) const;
  Status Attempt(std::size_t candidate);
  Status Assess(RunState state, Verdict& verdict,
                std::vector<QoiEvidence>& evidence,
                std::vector<QoiVerdict>& verdicts);
  Status Finish(RunState state);
  Status RefineOrFinish();

  SolverFamily& family_;
  // The caller's request, read once, after the first reading, into a copy
  // that no callback can change.
  const FamilyRequest& caller_request_;
  FamilyRequest request_;
  const Clock& clock_;
  std::optional<Nanoseconds> given_start_;
  const RunCancellation* cancellation_;
  RunEventSink sink_;
  // The descriptor, its weights and tolerances pointing to the copies below.
  FamilyDescriptor descriptor_;
  std::vector<double> weights_;
  std::vector<double> tolerances_;
  FamilyRunResult& result_;
  double limit_seconds_ = 0.0;
  std::uint32_t limit_ = 1;
  Nanoseconds start_{0};
  Nanoseconds last_{0};
  // The measured rate: the time of the accepted solves over their weighted
  // work.
  Nanoseconds solve_time_{0};
  double solve_weight_ = 0.0;
  std::uint32_t attempt_index_ = 0;
  // The selection, once made (the object in result_.selection).
  const FamilySelection* selection_ = nullptr;
  // The current attempt.
  std::size_t candidate_ = 0;
  std::vector<bool> solved_;
  Stop stopped_ = Stop::kNone;
  bool solve_failed_ = false;
  // An error of the engine inside Require(), which ends the request.
  Status fatal_;
};

Status Runner::Read(RunPhase phase) {
  const Nanoseconds now = clock_.Now();
  if (now < start_) {
    return Broken("engine.run.adapter: the clock went back");
  }
  // now >= start_: the difference overflows only if start_ < 0 <= now.
  if (start_.count() < 0 && now.count() > kMaxNs + start_.count()) {
    return Status(ErrorCode::kOverflow,
                  "engine.run.adapter: the time overflows");
  }
  const Nanoseconds elapsed = now - start_;
  if (elapsed < last_) {
    return Broken("engine.run.adapter: the clock went back");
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

std::optional<Nanoseconds> Runner::Predict(const FamilyLevel& level) const {
  if (!(solve_weight_ > 0.0)) {
    return std::nullopt;
  }
  if (!level.predicted_work.has_value() ||
      !std::isfinite(*level.predicted_work) || *level.predicted_work < 0.0) {
    return Nanoseconds(kMaxNs);
  }
  return Ceil(static_cast<double>(solve_time_.count()) * *level.predicted_work /
              solve_weight_);
}

std::optional<Nanoseconds> Runner::PredictRemaining(
    const FamilyCandidate& candidate) const {
  Nanoseconds sum{0};
  for (std::size_t i = 0; i < candidate.levels.size(); ++i) {
    if (i < solved_.size() && solved_[i]) {
      continue;
    }
    const std::optional<Nanoseconds> time = Predict(candidate.levels[i]);
    if (!time.has_value()) {
      return std::nullopt;
    }
    sum =
        (*time > Nanoseconds(kMaxNs) - sum) ? Nanoseconds(kMaxNs) : sum + *time;
  }
  return sum;
}

bool Runner::Fits(Nanoseconds more) const {
  // kMaxNs stands for an unbounded prediction (or one beyond the range of
  // Nanoseconds): it never fits.
  if (more == Nanoseconds(kMaxNs) || more > Nanoseconds(kMaxNs) - last_) {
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
  const std::size_t targets = descriptor_.tolerances.size();
  try {
    evidence.assign(targets, QoiEvidence{});
    verdicts.assign(targets, QoiVerdict{});
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  const FamilyAttempt* last =
      result_.attempts.empty() ? nullptr : &result_.attempts.back();
  EvidenceClass evidence_class = EvidenceClass::kPosteriorEstimate;
  if (last != nullptr && selection_ != nullptr) {
    evidence_class = selection_->candidates[last->candidate].evidence_class;
  }
  for (std::size_t i = 0; i < targets; ++i) {
    QoiEvidence& qoi = evidence[i];
    qoi.tolerance = descriptor_.tolerances[i];
    qoi.evidence_class = evidence_class;
    if (state == RunState::kCompleted && last != nullptr &&
        last->estimates.size() == targets) {
      const ErrorAssessment& assessment = last->estimates[i];
      qoi.applicable = assessment.available();
      qoi.estimate = assessment.estimate();
    }
  }
  AssessmentInput input;
  input.mode = request_.mode;
  input.state = state;
  input.budget = request_.budget;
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
  result_.charges.weighted_work =
      WeighFamilyWork(result_.charges.solve_work, descriptor_.weights);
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

Status Runner::Require(std::size_t level) noexcept {
  const FamilyCandidate& candidate = selection_->candidates[candidate_];
  if (level >= candidate.levels.size()) {
    fatal_ = Broken("engine.run.adapter: a level out of range");
    return fatal_;
  }
  if (solved_[level]) {
    return Status::Ok();
  }
  if (stopped_ != Stop::kNone || solve_failed_ || !fatal_.ok()) {
    return Status(ErrorCode::kInvalidState, "engine.run.adapter: stopped");
  }
  FamilyAttempt& attempt = result_.attempts.back();
  const Nanoseconds before = last_;
  FamilySolveOutcome outcome;
  if (Status status = family_.Solve(result_.attempts.size() - 1, candidate_,
                                    level, outcome);
      !status.ok()) {
    fatal_ = status;
    return status;
  }
  for (FamilyWork* sum : {&attempt.solve_work, &result_.charges.solve_work}) {
    if (Status status = AddFamilyWork(*sum, outcome.work); !status.ok()) {
      fatal_ = status;
      return status;
    }
  }
  if (!outcome.status.ok()) {
    attempt.solve_status = outcome.status;
    solve_failed_ = true;
    return outcome.status;
  }
  solve_weight_ += WeighFamilyWork(outcome.work, descriptor_.weights);
  const bool delivered = level + 1 == candidate.levels.size();
  if (Status status =
          Publish(RunEventKind::kSolved,
                  delivered ? RunPhase::kSolve : RunPhase::kEstimation,
                  candidate.levels[level].steps);
      !status.ok()) {
    fatal_ = status;
    return status;
  }
  solve_time_ += last_ - before;
  solved_[level] = true;
  if (delivered) {
    return Status::Ok();
  }
  // A safe point: the levels still to come have not started.
  stopped_ = Check(PredictRemaining(candidate));
  if (stopped_ != Stop::kNone) {
    return Status(ErrorCode::kInvalidState, "engine.run.adapter: stopped");
  }
  return Status::Ok();
}

Status Runner::CheckCandidate(std::optional<std::size_t> index) const {
  const std::vector<FamilyCandidate>& candidates = selection_->candidates;
  if (!index.has_value() || *index >= candidates.size() ||
      !candidates[*index].admissible || candidates[*index].levels.empty()) {
    return Broken(
        "engine.run.adapter: the family gave a candidate out of range, "
        "inadmissible or without levels");
  }
  return Status::Ok();
}

Status Runner::Attempt(std::size_t candidate_index) {
  if (Status status = CheckCandidate(candidate_index); !status.ok()) {
    return status;
  }
  const FamilyCandidate& candidate = selection_->candidates[candidate_index];
  candidate_ = candidate_index;
  try {
    FamilyAttempt attempt;
    attempt.candidate = candidate_index;
    result_.attempts.push_back(std::move(attempt));
    solved_.assign(candidate.levels.size(), false);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  if (Status status = Publish(RunEventKind::kAttemptStarted, RunPhase::kControl,
                              candidate.steps);
      !status.ok()) {
    return status;
  }
  const Nanoseconds started = last_;
  if (const Stop stop = Check(PredictRemaining(candidate));
      stop != Stop::kNone) {
    stopped_ = stop;
    return Status::Ok();
  }
  std::vector<ErrorAssessment> estimates;
  FamilyWork work;
  Status status = family_.Estimate(result_.attempts.size() - 1, candidate_index,
                                   *this, estimates, work);
  FamilyAttempt& attempt = result_.attempts.back();
  for (FamilyWork* sum :
       {&attempt.estimate_work, &result_.charges.estimate_work}) {
    if (Status added = AddFamilyWork(*sum, work); !added.ok()) {
      return added;
    }
  }
  if (!fatal_.ok()) {
    return fatal_;
  }
  if (stopped_ != Stop::kNone || solve_failed_) {
    if (status.ok()) {
      return Broken(
          "engine.run.adapter: the estimate returned Ok after a failed "
          "solve");
    }
    attempt.time = last_ - started;
    return Status::Ok();
  }
  if (!status.ok()) {
    return status;
  }
  if (estimates.size() != descriptor_.tolerances.size()) {
    return Broken("engine.run.adapter: the estimates are not one per target");
  }
  // Only estimates of realised solves count (R8): every level of the
  // attempt, the delivered one included, must have been solved.
  for (const bool solved : solved_) {
    if (!solved) {
      return Broken(
          "engine.run.adapter: an estimate without every solve of the "
          "attempt");
    }
  }
  attempt.estimates = std::move(estimates);
  if (Status published =
          Publish(RunEventKind::kEstimated, RunPhase::kEstimation);
      !published.ok()) {
    return published;
  }
  attempt.time = last_ - started;
  return Status::Ok();
}

std::optional<std::size_t> Runner::FallbackStart() const {
  const std::vector<FamilyCandidate>& candidates = selection_->candidates;
  std::optional<std::size_t> best;
  double best_work = 0.0;
  bool best_bounded = false;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const FamilyCandidate& candidate = candidates[i];
    if (!candidate.admissible || candidate.levels.empty()) {
      continue;
    }
    bool bounded = true;
    double work = 0.0;
    for (const FamilyLevel& level : candidate.levels) {
      if (!level.predicted_work.has_value() ||
          !std::isfinite(*level.predicted_work)) {
        bounded = false;
        break;
      }
      work += *level.predicted_work;
    }
    bounded = bounded && std::isfinite(work);
    const bool better = !best.has_value() || (bounded && !best_bounded) ||
                        (bounded && best_bounded && work < best_work);
    if (better) {
      best = i;
      best_work = work;
      best_bounded = bounded;
    }
  }
  return best;
}

Status Runner::Select(bool& go_on) {
  go_on = false;
  FamilySelection selection;
  if (Status status = family_.Candidates(selection); !status.ok()) {
    return status;
  }
  try {
    selection_ = &result_.selection.emplace(std::move(selection));
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  if (Status status = Publish(RunEventKind::kSelected, RunPhase::kSelection);
      !status.ok()) {
    return status;
  }
  // The basis is decided before the safe point, which may stop the
  // request with it recorded; a cancellation there wins over infeasible.
  const FamilySelection& made = *selection_;
  std::optional<std::size_t> start;
  if (made.chosen.has_value()) {
    if (Status status = CheckCandidate(made.chosen); !status.ok()) {
      return status;
    }
    result_.basis = FamilyBasis::kPrediction;
    limit_ = 1;
    start = made.chosen;
  } else {
    bool predicted = false;
    for (const FamilyCandidate& candidate : made.candidates) {
      predicted = predicted || candidate.predicted;
    }
    start = predicted ? std::nullopt : FallbackStart();
    result_.basis = start.has_value() ? FamilyBasis::kNoPrediction
                                      : FamilyBasis::kInfeasible;
    limit_ = request_.refinement_limit;
  }
  if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  if (!start.has_value()) {
    return Finish(RunState::kInfeasible);
  }
  candidate_ = *start;
  go_on = true;
  return Status::Ok();
}

Status Runner::RefineOrFinish() {
  for (;;) {
    // The attempt is assessed on the cost so far, its peak memory included:
    // a budget exceeded there allows no refinement.
    if (!MeasureMemory()) {
      return Finish(RunState::kInternalError);
    }
    Verdict verdict;
    std::vector<QoiEvidence> evidence;
    std::vector<QoiVerdict> verdicts;
    if (Status status =
            Assess(RunState::kCompleted, verdict, evidence, verdicts);
        !status.ok()) {
      return Finish(RunState::kInternalError);
    }
    if (verdict.outcome != Outcome::kTargetMissed &&
        verdict.outcome != Outcome::kAssessmentUnavailable) {
      return Finish(RunState::kCompleted);
    }
    FamilyAttempt& done = result_.attempts.back();
    if (result_.attempts.size() > limit_) {
      // The attempts made exceed the refinements allowed by one; the
      // assessment of the last of them is the verdict below, not recorded
      // here, as RunOde() records none after its retry.
      done.refinement = FamilyRefinement::kLimit;
      return Finish(RunState::kCompleted);
    }
    done.verdict = verdict;
    const Result<std::optional<std::size_t>> next =
        family_.Refine(done.candidate, done.estimates);
    if (!next.ok()) {
      return next.status();
    }
    if (!next->has_value()) {
      done.refinement = FamilyRefinement::kNoCandidate;
      return Finish(RunState::kCompleted);
    }
    if (Status status = CheckCandidate(*next); !status.ok()) {
      return status;
    }
    const FamilyCandidate& refined = selection_->candidates[**next];
    solved_.clear();
    // Every accepted solve so far was measured, so there is a rate.
    const Nanoseconds predicted =
        PredictRemaining(refined).value_or(Nanoseconds(kMaxNs));
    done.refinement_predicted_time = predicted;
    if (Seconds(last_) >= limit_seconds_ || !Fits(predicted)) {
      done.refinement = FamilyRefinement::kOverBudget;
      return Finish(RunState::kCompleted);
    }
    done.refinement = FamilyRefinement::kScheduled;
    attempt_index_ = static_cast<std::uint32_t>(result_.attempts.size());
    if (Status status = Publish(RunEventKind::kRetryScheduled,
                                RunPhase::kControl, refined.steps);
        !status.ok()) {
      return status;
    }
    if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
      return StopAndAssess(stop);
    }
    if (Status status = Attempt(**next); !status.ok()) {
      return status;
    }
    if (stopped_ != Stop::kNone) {
      return StopAndAssess(stopped_);
    }
    if (solve_failed_) {
      return Finish(RunState::kSolverFailure);
    }
  }
}

Status Runner::Start() {
  if (given_start_.has_value()) {
    start_ = *given_start_;
  } else {
    start_ = clock_.Now();
  }
  request_ = caller_request_;
  if (Status status = CheckRequest(request_); !status.ok()) {
    return status;
  }
  limit_seconds_ = request_.budget.wall_time_seconds;
  descriptor_ = family_.Descriptor();
  if (Status status = CheckWork(descriptor_); !status.ok()) {
    return status;
  }
  try {
    weights_.assign(descriptor_.weights.begin(), descriptor_.weights.end());
    tolerances_.assign(descriptor_.tolerances.begin(),
                       descriptor_.tolerances.end());
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  descriptor_.weights = weights_;
  descriptor_.tolerances = tolerances_;
  return Status::Ok();
}

Status Runner::Run() {
  if (Status status = Start(); !status.ok()) {
    return status;
  }
  if (Status status = Emit(RunEventKind::kRequestStarted, 0); !status.ok()) {
    return status;
  }
  if (const Stop stop = Check(std::nullopt); stop != Stop::kNone) {
    return StopAndAssess(stop);
  }
  // Checked where RunOde()'s selection checks its targets.
  if (Status status = CheckTolerances(descriptor_); !status.ok()) {
    return status;
  }
  bool go_on = false;
  if (Status status = Select(go_on); !status.ok() || !go_on) {
    return status;
  }
  if (Status status = Attempt(candidate_); !status.ok()) {
    return status;
  }
  if (stopped_ != Stop::kNone) {
    return StopAndAssess(stopped_);
  }
  if (solve_failed_) {
    return Finish(RunState::kSolverFailure);
  }
  return RefineOrFinish();
}

}  // namespace
}  // namespace internal_engine_run_adapter

Status AddFamilyWork(FamilyWork& sum, const FamilyWork& more) noexcept {
  constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
  FamilyWork next = sum;
  for (std::size_t i = 0; i < kFamilyWorkCounters; ++i) {
    const std::int64_t from = more.counts[i];
    std::int64_t& to = next.counts[i];
    if (from < 0 || to < 0 || from > kMax - to) {
      return Status(ErrorCode::kOverflow,
                    "engine.run.adapter: a count would overflow");
    }
    to += from;
  }
  sum = next;
  return Status::Ok();
}

double WeighFamilyWork(const FamilyWork& work,
                       std::span<const double> weights) noexcept {
  double sum = 0.0;
  const std::size_t n = weights.size() < kFamilyWorkCounters
                            ? weights.size()
                            : kFamilyWorkCounters;
  for (std::size_t i = 0; i < n; ++i) {
    sum += weights[i] * static_cast<double>(work.counts[i]);
  }
  return sum;
}

std::string_view FamilyBasisName(FamilyBasis basis) noexcept {
  switch (basis) {
    case FamilyBasis::kNone:
      return "none";
    case FamilyBasis::kPrediction:
      return "prediction";
    case FamilyBasis::kNoPrediction:
      return "no_prediction";
    case FamilyBasis::kInfeasible:
      return "infeasible";
  }
  return {};
}

Result<FamilyRunResult> RunFamily(SolverFamily& family,
                                  const FamilyRequest& request,
                                  const FamilyControl& control) noexcept {
  try {
    FamilyRunResult result;
    internal_engine_run_adapter::Runner runner(family, request, control,
                                               result);
    if (Status status = runner.Run(); !status.ok()) {
      return status;
    }
    return result;
  } catch (const std::bad_alloc&) {
    return internal_engine_run_adapter::OutOfMemory();
  }
}

}  // namespace imce
