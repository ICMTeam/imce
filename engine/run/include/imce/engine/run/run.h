// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.run: execution of a relaxation ODE request with
 *   whole-request accounting (R10), event publication, cancellation at safe
 *   points and at most one retry within the remaining budget.
 *
 * RunOde() carries one request through
 * `select -> attempt { solve N, solve 2N, estimate } -> [retry] -> assess`:
 *
 * 1. **Selection.** SelectOde() of engine.select chooses a method card and a
 *    number of coarse steps N from predictions (it runs no solve). No choice
 *    gives RunState::kInfeasible and no solve.
 * 2. **Attempt.** Global step doubling (EstimateStepDoubling() of
 *    kernels.estimate, with the card's order and safety factor) observes
 *    the solutions of Solve() of solvers.ode with N and with 2N uniform
 *    steps: the endpoint for an `endpoint` target, the values at the
 *    caller's observation times for a `sampled_max` target. Each solve runs
 *    once per attempt; every target is estimated from the same two solves.
 *    The finer solution (2N steps) is the delivered one.
 * 3. **Retry.** After the first attempt the run is assessed (Assess() of
 *    engine.assess, on the cost measured so far). If the outcome is
 *    `target_missed` or `assessment_unavailable`, one retry may follow, with
 *    the same card and N' coarse steps (that assessment includes the peak
 *    memory measured then, so an exceeded memory budget allows no retry):
 *    the smallest number of the ladder
 *    (OdeRuleLadder()) above N for which every target's estimate scaled by
 *    @f$(N/N')^p@f$ is within its tolerance, or 2N if an estimate is
 *    unavailable. It must be a candidate of the selection that is neither
 *    unstable nor outside its estimator's applicability, and its predicted
 *    time (see "Budget") must fit the remaining budget. There is never a
 *    second retry (RetryDecision).
 * 4. **Assessment.** The verdict is Assess() of the last attempt's evidence
 *    (class of the card's estimator; the estimate, or not applicable when
 *    the estimate is unavailable), the budget and the cost of the whole
 *    request: the wall time up to the reading of `assessed`, taken after
 *    peak memory is measured and before Assess(), a pure function of it,
 *    runs. The normal path never reads a reference (R9).
 *
 * **Events and time.** Each step above publishes events (RunEventKind) to
 * the caller's sink, in order, and keeps them in the result. Every event
 * reads the request's clock exactly once and nothing else reads it: the
 * event's `elapsed` is that reading minus the reading of the first event.
 * The interval between two consecutive events is charged to one phase
 * (RunPhase), named by the later event, so the phase times add up to the
 * wall time of the request, exactly: selection, the estimation (the solve
 * with N steps, which only the estimate needs, and the estimate itself),
 * the delivered solve, control (starting an attempt, scheduling a retry,
 * stopping) and the assessment. Copying the request's inputs counts as
 * selection. The solves of the retry are charged like those of the first
 * attempt, and every work count of every solve (a failed one included:
 * kernels.time and kernels.observe counters) and of every estimate is added
 * to the request (RunCharges).
 *
 * **Safe points.** The cancellation flag and the time budget are checked
 * at the events that precede work: `request_started` (before selection),
 * `selected` (before the choice is acted on), `attempt_started` (before the
 * solve with N steps), `solved` with N steps (before the solve with 2N) and
 * `retry_scheduled`. A cancellation seen there gives RunState::kCancelled;
 * a budget that does not admit the next step gives
 * RunState::kStoppedByBudget. Either publishes `stopped`, starts no further
 * solve and is assessed as usual, so the result is a complete record
 * (`failed`/`cancelled` or `budget_exceeded`).
 *
 * **Budget.** Times are compared with the budget in seconds, as Assess()
 * compares the measured wall time. At a safe point the request goes on only
 * if the elapsed time is below the budget and, once a solve of the request
 * has been measured,
 * the solves still to come in the attempt fit the remaining time: their
 * predicted time is their predicted weighted work (PredictOdeWork(),
 * OdeWorkWeights()) times the measured rate, the measured time of the
 * solves so far (each from the event before it to its `solved`) over their
 * realised weighted work, rounded up to a nanosecond. At `attempt_started`
 * these are the solves with N and 2N steps, at `solved` with N steps the
 * solve with 2N; the retry is scheduled only if both its solves fit at
 * `estimated`. The first solve of a request has no measured rate: it starts
 * if the elapsed time is below the budget, and only it can take the wall
 * time past the budget when the rate holds (a solve is not interrupted).
 *
 * **Inputs and callbacks (R11).** RunOde() copies the cards and the request
 * when it starts, before the first event is published, so a callback that
 * changes the caller's cards, request or observation times changes nothing.
 * The sink receives a copy of each event and nothing it does is read back;
 * the step observer is that of Solve() (ADR 0013) and sees a copy of each
 * level. Neither may modify the clock, except a test clock whose advance
 * stands for the passage of time (for example a step observer that advances
 * a ManualClock with the work); a cancellation they request is seen at the
 * next safe point.
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_RUN_RUN_H_
#define IMCE_ENGINE_RUN_RUN_H_

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {

/**
 * @brief The version of the event schema (research/interfaces/events.json).
 * @return `0.1.0`.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view RunEventSchemaVersion() noexcept;

/**
 * @brief The kind of an event.
 * @ingroup imce_engine
 */
enum class RunEventKind : std::uint8_t {
  kRequestStarted,  ///< `request_started`: the clock's first reading.
  kSelected,        ///< `selected`: the selection is made.
  kAttemptStarted,  ///< `attempt_started`: an attempt begins.
  kSolved,          ///< `solved`: a solve of an attempt is done.
  kEstimated,       ///< `estimated`: every target of an attempt is
                    ///< estimated.
  kRetryScheduled,  ///< `retry_scheduled`: the retry is decided.
  kStopped,         ///< `stopped`: a cancellation or the budget stopped
                    ///< the request.
  kAssessed,        ///< `assessed`: the verdict is made; the last event.
};

/**
 * @brief Every event kind, in the order of events.json.
 * @return A view of static storage.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const RunEventKind> RunEventKinds() noexcept;

/**
 * @brief The name of an event kind, for example `solved`.
 * @param[in] kind An event kind.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view RunEventKindName(RunEventKind kind) noexcept;

/**
 * @brief The fields of an event (RunEvent), by the names of events.json.
 * @return A view of static storage, in the order of events.json.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const std::string_view> RunEventFields() noexcept;

/**
 * @brief The phase an interval between two events is charged to.
 * @ingroup imce_engine
 */
enum class RunPhase : std::uint8_t {
  kSelection,   ///< `selection`: up to `selected`.
  kEstimation,  ///< `estimation`: up to `solved` with N steps and up to
                ///< `estimated`.
  kSolve,       ///< `solve`: up to `solved` with 2N steps.
  kControl,     ///< `control`: up to `attempt_started`, `retry_scheduled`
                ///< and `stopped`.
  kAssessment,  ///< `assessment`: up to `assessed`.
};

/**
 * @brief The number of phases.
 * @ingroup imce_engine
 */
inline constexpr std::size_t kRunPhases = 5;

/**
 * @brief Every phase, in the order of events.json.
 * @return A view of static storage.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const RunPhase> RunPhases() noexcept;

/**
 * @brief The name of a phase, for example `selection`.
 * @param[in] phase A phase.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view RunPhaseName(RunPhase phase) noexcept;

/**
 * @brief One event.
 * @ingroup imce_engine
 */
struct RunEvent {
  /// `sequence`: 0 for the first event, then consecutive.
  std::uint64_t sequence = 0;
  /// `kind`.
  RunEventKind kind = RunEventKind::kRequestStarted;
  /// `attempt`: 0 for the first attempt, 1 for the retry (also before
  /// the first attempt: 0).
  std::uint32_t attempt = 0;
  /// `elapsed_ns`: the clock's reading at this event minus its reading at
  /// `request_started`.
  Nanoseconds elapsed{0};
  /// `steps`: the steps of the solve for `solved`, the coarse steps for
  /// `attempt_started` and `retry_scheduled`, otherwise 0.
  std::uint64_t steps = 0;
  /// `state`: how the request ended, for `stopped` and `assessed`;
  /// otherwise RunState::kCompleted.
  RunState state = RunState::kCompleted;
  /// `outcome`: the verdict's outcome for `assessed`; otherwise
  /// Outcome::kFailed.
  Outcome outcome = Outcome::kFailed;
  /// `reason`: the verdict's failure reason for `assessed`; otherwise
  /// FailureReason::kNone.
  FailureReason reason = FailureReason::kNone;
};

/**
 * @brief The function of an event sink: called with its data and a copy
 *   of the event, valid only until the call returns. Nothing it does is
 *   read back (R11).
 * @ingroup imce_engine
 */
using RunEventFunction = void (*)(void* data, const RunEvent& event) noexcept;

/**
 * @brief An optional event sink; none when `notify` is null.
 * @ingroup imce_engine
 */
struct RunEventSink {
  /// Called once per event, in order, on the thread of RunOde().
  RunEventFunction notify = nullptr;
  /// Passed to `notify`.
  void* data = nullptr;
};

/**
 * @brief A cancellation flag: requested from any thread, seen by RunOde()
 *   at its safe points.
 * @ingroup imce_engine
 */
class RunCancellation {
 public:
  /**
   * @brief Requests cancellation; it cannot be withdrawn.
   * @note Thread-safe.
   * @ingroup imce_engine
   */
  void Request() noexcept { requested_.store(true, std::memory_order_release); }

  /**
   * @brief Whether cancellation was requested.
   * @return True once Request() was called.
   * @note Thread-safe.
   * @ingroup imce_engine
   */
  [[nodiscard]] bool requested() const noexcept {
    return requested_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<bool> requested_{false};
};

/**
 * @brief A relaxation ODE request.
 * @ingroup imce_engine
 */
struct OdeRunRequest {
  /// The mode, passed to the assessment; the run never reads a reference.
  RequestMode mode = RequestMode::kNormal;
  /// The model: @f$\varepsilon@f$, @f$u_0@f$ and the interval.
  RelaxationModel model;
  /// The devices of the budget; at least one.
  std::span<const std::string_view> devices;
  /// The targets: at least one, each QoI at most once.
  std::span<const SelectTarget> targets;
  /// The observation times of a `sampled_max` target, in the interval;
  /// at least one if there is such a target.
  std::span<const double> sample_times;
  /// The budget of the whole request.
  AssessBudget budget;
};

/**
 * @brief How RunOde() is driven.
 * @ingroup imce_engine
 */
struct RunControl {
  /// The clock; SteadyClock() when null. It must outlive the call.
  const Clock* clock = nullptr;
  /// The cancellation flag; none when null. It must outlive the call.
  const RunCancellation* cancellation = nullptr;
  /// The event sink.
  RunEventSink sink;
  /// The step observer of every solve (OdeContext::observer of solvers.ode):
  /// called for each level of each solve, in order, on the thread of
  /// RunOde(); none when its `notify` is null.
  OdeStepObserver step_observer;
};

/**
 * @brief The evidence of one target in one attempt.
 * @ingroup imce_engine
 */
struct TargetEstimate {
  /// The step-doubling result: an estimate of the error of the finer
  /// solution, or assessment_unavailable with its reason.
  ErrorAssessment assessment;
};

/**
 * @brief One attempt: a card, N, its two solves and its estimates.
 * @ingroup imce_engine
 */
struct OdeAttempt {
  /// The index of the selection's candidate it runs.
  std::size_t candidate = 0;
  /// The card id.
  std::string card;
  /// N: the coarse steps (the finer solve has 2N).
  std::uint64_t coarse_steps = 0;
  /// The realised work of the solve with N steps, if it was accepted.
  std::optional<OdeWorkCounts> coarse_work;
  /// The realised work of the solve with 2N steps, if it was accepted.
  std::optional<OdeWorkCounts> fine_work;
  /// The kernels.time work of every solve of the attempt, a failed one
  /// included.
  TimeWork time_work;
  /// The kernels.observe work of every solve of the attempt.
  ObserveWork observe_work;
  /// The work of the estimator (every target).
  EstimateWork estimate_work;
  /// The estimate of each target, in target order; empty unless the
  /// attempt was estimated.
  std::vector<TargetEstimate> estimates;
  /// The failure of a solve, or Ok.
  Status solve_status;
  /// The endpoint of the finer solution, if it was run.
  std::optional<double> endpoint;
  /// The finer solution at the observation times, if it was run with a
  /// `sampled_max` target.
  std::vector<double> samples;
  /// Its time: from its `attempt_started` to its last event.
  Nanoseconds time{0};
};

/**
 * @brief Whether the run retried and why not.
 * @ingroup imce_engine
 */
enum class RetryDecision : std::uint8_t {
  kNotNeeded,    ///< The first attempt ended otherwise than `target_missed`
                 ///< or `assessment_unavailable`, or none ran to its end.
  kScheduled,    ///< One retry was scheduled (`retry_scheduled`); it ran
                 ///< if a second attempt with solves is recorded.
  kNoCandidate,  ///< No admissible N' on the ladder.
  kOverBudget,   ///< The retry's predicted time does not fit the budget.
};

/**
 * @brief Everything charged to the request (R10).
 * @ingroup imce_engine
 */
struct RunCharges {
  /// The time charged to each phase, indexed by RunPhase.
  std::array<Nanoseconds, kRunPhases> phase_time{};
  /// The wall time: the `elapsed` of the last event, the sum of
  /// `phase_time`.
  Nanoseconds wall_time{0};
  /// The kernels.time work of every solve of every attempt, a failed one
  /// included, summed.
  TimeWork time_work;
  /// The kernels.observe work of every solve of every attempt, summed.
  ObserveWork observe_work;
  /// The raw counts of `time_work` that the work weights apply to.
  OdeWorkCounts solve_work;
  /// The work of every estimate of every attempt, summed.
  EstimateWork estimate_work;
  /// `solve_work` weighted with OdeWorkWeights().
  double weighted_work = 0.0;
  /// Peak host memory, measured when the assessment starts.
  ByteAmount peak_memory = ByteAmount::Measured(0);
};

/**
 * @brief The record of a request.
 * @ingroup imce_engine
 */
struct OdeRunResult {
  /// The selection; empty if the request stopped before it.
  std::optional<OdeSelection> selection;
  /// The attempts, at most two.
  std::vector<OdeAttempt> attempts;
  /// The retry decision.
  RetryDecision retry = RetryDecision::kNotNeeded;
  /// The predicted time of the retry's two solves, when one was
  /// considered.
  std::optional<Nanoseconds> retry_predicted_time;
  /// The verdict of the first attempt, when a retry was considered.
  std::optional<Verdict> first_verdict;
  /// Every event, in order.
  std::vector<RunEvent> events;
  /// How the request ended.
  RunState state = RunState::kCompleted;
  /// The evidence the verdict judged, in target order.
  std::vector<QoiEvidence> evidence;
  /// The judgement of each target.
  std::vector<QoiVerdict> qoi_verdicts;
  /// The verdict.
  Verdict verdict;
  /// The charges.
  RunCharges charges;
};

/**
 * @brief Runs a relaxation ODE request (see the file description).
 * @param[in] cards The method cards.
 * @param[in] request The request.
 * @param[in] control The clock, the cancellation flag and the sink.
 * @return The record; kInvalidArgument, before any event, if the budget's
 *   wall time is not finite and positive or its memory is zero, or a
 *   `sampled_max` target has no observation time; the refusal of
 *   SelectOde() (see there), after `request_started`; kOverflow if a work
 *   count or a time would overflow; kAllocation; or kInternal if the clock
 *   goes backwards.
 * @note Not thread-safe for one sink or step observer; runs on the host
 *   only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<OdeRunResult> RunOde(std::span<const MethodCard> cards,
                                          const OdeRunRequest& request,
                                          const RunControl& control) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_RUN_RUN_H_
