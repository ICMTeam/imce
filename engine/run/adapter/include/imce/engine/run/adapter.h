// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.run adapter: the solver family adapter and its registry
 *   entry for the relaxation ODE. RunFamily() drives any solver family
 *   through four operations and one work-count type, with the control loop,
 *   events, safe points, budget and accounting of RunOde() (engine.run);
 *   OdeFamily registers the relaxation ODE through it.
 *
 * **The family.** A solver family (SolverFamily) is a class that holds its
 * problem and implements four operations:
 *
 * 1. `Candidates`: the searched set (FamilySelection). Each candidate
 *    (FamilyCandidate) names the solves an attempt makes, at refinement
 *    levels (FamilyLevel) of which the last is delivered, with each
 *    level's predicted weighted work; whether the family has an accuracy
 *    prediction for it; whether it may be run (admissible: stable, its
 *    estimator applicable, E1); and the class of its evidence. The family
 *    may choose one: the candidate predicted to meet every target.
 * 2. `Solve`: one solve of a candidate at one of its levels, with its
 *    realised work and its own failure.
 * 3. `Estimate`: the error estimate of every target from the attempt's
 *    solves, which it asks the engine for (FamilySolves::Require()), so the
 *    engine runs, charges and publishes each solve when the estimator needs
 *    it.
 * 4. `Refine`: after an attempt whose targets are not shown met, the
 *    candidate of the next attempt, from that attempt's estimates, or none.
 *
 * Its work is counted in one type, FamilyWork: up to kFamilyWorkCounters
 * non-negative counters, named and weighted by the family's descriptor
 * (FamilyDescriptor), which also gives the tolerance of each target. The
 * weighted work is the sum, in counter order from 0.0, of weight times
 * count (WeighFamilyWork()). Adding a family needs no change of
 * engine.select, engine.run or engine.record: it is a new class.
 *
 * **The control loop.** RunFamily() carries one request through
 * `select -> attempt { solves, estimate } -> [refine -> attempt]... ->
 * assess`, publishing the events of engine.run (RunEvent, schema 0.1.0 of
 * research/interfaces/events.json, unchanged):
 *
 * - `request_started` at the clock's first reading, then a safe point;
 * - `Candidates`, then `selected` (phase selection) and a safe point. The
 *   basis of the selection (FamilyBasis) is then decided:
 *   - **prediction**: the family chose a candidate; it is run, and at most
 *     one refinement follows (the retry of RunOde());
 *   - **no prediction**: the family chose none and has no accuracy
 *     prediction for any candidate. The run falls back to bounded a
 *     posteriori refinement: it starts at the admissible candidate of least
 *     predicted weighted work over its levels (a level without a
 *     prediction counts as unbounded; ties: the first), and at most
 *     FamilyRequest::refinement_limit refinements follow;
 *   - **infeasible**: otherwise (some candidate has a prediction but none
 *     is predicted to meet the targets, or there is no admissible
 *     candidate to start from). No solve runs and the request ends with
 *     RunState::kInfeasible.
 * - an attempt: `attempt_started` (phase control, its `steps` the
 *   candidate's) and a safe point; then `Estimate`, during which each
 *   solve the estimator requires runs once and publishes `solved` (its
 *   `steps` the level's; phase solve for the delivered level, estimation
 *   for the others), a level that is not delivered being followed by a
 *   safe point; then `estimated` (phase estimation).
 * - after an attempt with every solve accepted and every target
 *   estimated, the run is assessed (Assess() of engine.assess, on the cost
 *   so far and the peak memory measured then). Unless the outcome is
 *   `target_missed` or `assessment_unavailable` the request ends. Else a
 *   refinement is considered (FamilyRefinement): none if the attempts made
 *   already exceed the refinements allowed by one; otherwise `Refine`
 *   gives the candidate, which is scheduled only if the predicted time of
 *   all its levels fits the remaining budget (`retry_scheduled`, phase
 *   control, its `steps` the candidate's, then a safe point), and the next
 *   attempt follows.
 * - `stopped` (phase control) when a safe point stops the request, and
 *   `assessed` (phase assessment), the last event, whose reading ends the
 *   wall time the verdict judges.
 *
 * Every event reads the clock exactly once and nothing else reads it; the
 * interval between two consecutive events is charged to the phase named
 * above, so the phase times add up to the wall time exactly. Every solve's
 * work (a failed one included) and every estimate's work is added to the
 * request (R10). The safe points and the budget rule are those of
 * RunOde(): at a safe point a requested cancellation gives
 * RunState::kCancelled; an elapsed time at or above the budget, or, once a
 * solve has been measured, a predicted time of the solves still to come in
 * the attempt that does not fit, gives RunState::kStoppedByBudget. A
 * predicted time is a level's predicted weighted work times the measured
 * rate (the time of the accepted solves, each from the event before it to
 * its `solved`, over their weighted work), rounded up to a nanosecond. The
 * verdict is Assess() of the last attempt's estimates with the candidate's
 * evidence class; a solve's failure ends the request with
 * RunState::kSolverFailure. Only estimates of realised solves can establish
 * a target (R8); the normal path never reads a reference (R9).
 *
 * **The relaxation ODE.** OdeFamily is the family of RunOde(): its
 * candidates are those of SelectOde() (levels N and 2N, the steps of
 * `attempt_started` N; admissible if neither unstable nor inapplicable and
 * its card names a method of solvers.ode), its solves those of Solve() of
 * solvers.ode, its
 * estimate global step doubling per target as in RunOde(), and its
 * refinement the retry rule of RunOde() (the smallest N' of the ladder
 * whose scaled estimates are within every tolerance, or 2N when an
 * estimate is unavailable, among the candidates that are neither unstable
 * nor inapplicable). RunOdeFamily() is RunOde() through the adapter: on a
 * request for which SelectOde() chooses a candidate or some candidate has
 * a prediction it returns the result of RunOde(). On a request for which
 * no candidate has a prediction (SelectExclusion::kOutsideCalibration),
 * where RunOde() reports infeasible, RunFamily() of an OdeFamily falls back
 * to bounded refinement instead.
 *
 * **Inputs, callbacks and time (R10, R11).** RunFamily() copies the
 * request and the descriptor's weights and tolerances after its first clock
 * reading, before the first event; OdeFamily::Create() copies the cards and
 * the request, and the family reads only its copies. A caller that prepares
 * a family for one request reads the clock first and passes that reading
 * as FamilyControl::start, so the preparation is charged to the request
 * (to selection, as RunOde() charges its copy), as RunOdeFamily() does. The
 * sink receives a copy of each event and nothing it does is read back. A
 * predicted time that is unbounded, or beyond the range of Nanoseconds,
 * never fits the budget.
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_RUN_ADAPTER_H_
#define IMCE_ENGINE_RUN_ADAPTER_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {

/**
 * @brief The number of counters of FamilyWork.
 * @ingroup imce_engine
 */
inline constexpr std::size_t kFamilyWorkCounters = 24;

/**
 * @brief The work of a family: non-negative counters, named and weighted
 *   by the family's descriptor; counters it does not name stay zero.
 * @ingroup imce_engine
 */
struct FamilyWork {
  /// The counts.
  std::array<std::int64_t, kFamilyWorkCounters> counts{};
};

/**
 * @brief Adds work.
 * @param[in,out] sum The sum.
 * @param[in] more The work to add.
 * @return Ok; kOverflow, with `sum` unchanged, if a count of either is
 *   negative or a sum exceeds the largest std::int64_t.
 * @note Thread-safe for distinct arguments; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Status AddFamilyWork(FamilyWork& sum,
                                   const FamilyWork& more) noexcept;

/**
 * @brief The weighted work: starting from 0.0, for each counter i in
 *   order, the sum plus `weights[i]` times the count as a double.
 * @param[in] work The work.
 * @param[in] weights The weights; counters beyond them are not weighted.
 * @return The weighted work.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] double WeighFamilyWork(const FamilyWork& work,
                                     std::span<const double> weights) noexcept;

/**
 * @brief What the engine needs to know of a family besides its operations.
 * @ingroup imce_engine
 */
struct FamilyDescriptor {
  /// The family's name, for example `relaxation_ode`.
  std::string_view name;
  /// The names of the counters of FamilyWork it uses, in counter order; at
  /// most kFamilyWorkCounters.
  std::span<const std::string_view> counters;
  /// The weight of each counter, as many as `counters`: finite and
  /// non-negative.
  std::span<const double> weights;
  /// The tolerance of each target, in target order: at least one, each
  /// finite and positive.
  std::span<const double> tolerances;
};

/**
 * @brief One solve of an attempt.
 * @ingroup imce_engine
 */
struct FamilyLevel {
  /// The steps (or another size of the discretisation) published in its
  /// `solved` event.
  std::uint64_t steps = 0;
  /// Its predicted weighted work; none if it cannot be predicted (its
  /// predicted time is then unbounded once a rate is measured).
  std::optional<double> predicted_work;
};

/**
 * @brief One candidate of a family.
 * @ingroup imce_engine
 */
struct FamilyCandidate {
  /// Its name, for example a method card id.
  std::string name;
  /// The steps published in its `attempt_started` or `retry_scheduled`.
  std::uint64_t steps = 0;
  /// The solves an attempt makes, at least one; the last is delivered.
  std::vector<FamilyLevel> levels;
  /// Whether the family predicts its accuracy for every target.
  bool predicted = false;
  /// Whether it may be run: stable, its estimator applicable (E1).
  bool admissible = false;
  /// The class of its error evidence.
  EvidenceClass evidence_class = EvidenceClass::kPosteriorEstimate;
};

/**
 * @brief The searched set of a family.
 * @ingroup imce_engine
 */
struct FamilySelection {
  /// Every candidate.
  std::vector<FamilyCandidate> candidates;
  /// The candidate predicted to meet every target, if any; it must be
  /// admissible.
  std::optional<std::size_t> chosen;
};

/**
 * @brief The outcome of one solve.
 * @ingroup imce_engine
 */
struct FamilySolveOutcome {
  /// The solver's failure, or Ok.
  Status status;
  /// Its realised work, a failed solve's included.
  FamilyWork work;
};

/**
 * @brief The solves of the current attempt, as the engine gives them to
 *   SolverFamily::Estimate().
 * @ingroup imce_engine
 */
class FamilySolves {
 public:
  /**
   * @brief Makes sure the solve at a level of the attempt has run: on the
   *   first call for the level the engine calls SolverFamily::Solve(),
   *   charges and publishes it and reaches the safe point after it.
   * @param[in] level An index into the candidate's levels.
   * @return Ok once the solve was accepted; otherwise a non-OK status (a
   *   failed solve, a stop at the safe point, or an error of the engine),
   *   on which the estimate must return a non-OK status too.
   * @note Called on the thread of RunFamily() only.
   */
  [[nodiscard]] virtual Status Require(std::size_t level) noexcept = 0;

  FamilySolves() = default;
  FamilySolves(const FamilySolves&) = delete;
  FamilySolves& operator=(const FamilySolves&) = delete;
  FamilySolves(FamilySolves&&) = delete;
  FamilySolves& operator=(FamilySolves&&) = delete;

 protected:
  ~FamilySolves() = default;
};

/**
 * @brief A solver family: the four operations RunFamily() drives (see the
 *   file description).
 * @ingroup imce_engine
 */
class SolverFamily {
 public:
  SolverFamily() = default;
  SolverFamily(const SolverFamily&) = delete;
  SolverFamily& operator=(const SolverFamily&) = delete;
  SolverFamily(SolverFamily&&) = delete;
  SolverFamily& operator=(SolverFamily&&) = delete;
  virtual ~SolverFamily() = default;

  /**
   * @brief The family's counters, weights and tolerances; valid while the
   *   family lives.
   * @return The descriptor.
   */
  [[nodiscard]] virtual FamilyDescriptor Descriptor() const noexcept = 0;

  /**
   * @brief Operation 1: the searched set.
   * @param[out] selection The candidates and the choice.
   * @return Ok, or the family's refusal of its request, which ends the
   *   request after `request_started`.
   */
  [[nodiscard]] virtual Status Candidates(
      FamilySelection& selection) noexcept = 0;

  /**
   * @brief Operation 2: one solve.
   * @param[in] attempt The attempt's index (0 for the first).
   * @param[in] candidate The attempt's candidate.
   * @param[in] level An index into its levels.
   * @param[out] outcome The solver's failure and the realised work.
   * @return Ok, or an error that ends the request (not a solver failure).
   */
  [[nodiscard]] virtual Status Solve(std::size_t attempt, std::size_t candidate,
                                     std::size_t level,
                                     FamilySolveOutcome& outcome) noexcept = 0;

  /**
   * @brief Operation 3: the estimate of every target.
   * @param[in] attempt The attempt's index.
   * @param[in] candidate The attempt's candidate.
   * @param[in] solves The attempt's solves.
   * @param[out] estimates One assessment per target, in target order, on
   *   success.
   * @param[out] work The estimator's work (counted also on failure).
   * @return Ok, or non-OK (after a non-OK FamilySolves::Require(), or an
   *   error that ends the request).
   */
  [[nodiscard]] virtual Status Estimate(std::size_t attempt,
                                        std::size_t candidate,
                                        FamilySolves& solves,
                                        std::vector<ErrorAssessment>& estimates,
                                        FamilyWork& work) noexcept = 0;

  /**
   * @brief Operation 4: the candidate of the next attempt.
   * @param[in] candidate The last attempt's candidate.
   * @param[in] estimates Its estimates, one per target.
   * @return The admissible candidate to refine to, or none; or an error
   *   that ends the request.
   */
  [[nodiscard]] virtual Result<std::optional<std::size_t>> Refine(
      std::size_t candidate,
      std::span<const ErrorAssessment> estimates) noexcept = 0;
};

/**
 * @brief How the selection was made.
 * @ingroup imce_engine
 */
enum class FamilyBasis : std::uint8_t {
  kNone,          ///< The request stopped before the selection.
  kPrediction,    ///< The family chose a candidate by its prediction.
  kNoPrediction,  ///< No candidate has a prediction: bounded a posteriori
                  ///< refinement from the cheapest admissible candidate.
  kInfeasible,    ///< No candidate is predicted to meet the targets, or
                  ///< none is admissible to start from.
};

/**
 * @brief The name of a basis, for example `no_prediction`.
 * @param[in] basis A basis.
 * @return `none`, `prediction`, `no_prediction` or `infeasible`; empty for
 *   a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view FamilyBasisName(FamilyBasis basis) noexcept;

/**
 * @brief What followed an attempt.
 * @ingroup imce_engine
 */
enum class FamilyRefinement : std::uint8_t {
  kNotNeeded,    ///< The request ended otherwise than after an assessment
                 ///< of `target_missed` or `assessment_unavailable`.
  kScheduled,    ///< A refinement was scheduled (`retry_scheduled`).
  kNoCandidate,  ///< Refine gave no candidate.
  kOverBudget,   ///< The refinement's predicted time does not fit.
  kLimit,        ///< The refinements allowed were made.
};

/**
 * @brief A request of RunFamily().
 * @ingroup imce_engine
 */
struct FamilyRequest {
  /// The mode, passed to the assessment.
  RequestMode mode = RequestMode::kNormal;
  /// The budget of the whole request: a finite positive wall time and a
  /// positive memory.
  AssessBudget budget;
  /// The refinements allowed on the basis kNoPrediction: 1 to
  /// kFamilyRefinementLimit. On the basis kPrediction it is 1.
  std::uint32_t refinement_limit = 4;
};

/**
 * @brief The largest FamilyRequest::refinement_limit.
 * @ingroup imce_engine
 */
inline constexpr std::uint32_t kFamilyRefinementLimit = 64;

/**
 * @brief How RunFamily() is driven.
 * @ingroup imce_engine
 */
struct FamilyControl {
  /// The clock; SteadyClock() when null. It must outlive the call.
  const Clock* clock = nullptr;
  /// The cancellation flag; none when null. It must outlive the call.
  const RunCancellation* cancellation = nullptr;
  /// The event sink.
  RunEventSink sink;
  /// The request's first clock reading, taken by the caller before it
  /// prepared the family; when none, RunFamily() reads the clock first.
  std::optional<Nanoseconds> start;
};

/**
 * @brief One attempt.
 * @ingroup imce_engine
 */
struct FamilyAttempt {
  /// Its candidate.
  std::size_t candidate = 0;
  /// The work of its solves, failed ones included.
  FamilyWork solve_work;
  /// The work of its estimate.
  FamilyWork estimate_work;
  /// The estimate of each target, in target order; empty unless it was
  /// estimated.
  std::vector<ErrorAssessment> estimates;
  /// The failure of a solve, or Ok.
  Status solve_status;
  /// Its time: from its `attempt_started` to its last event.
  Nanoseconds time{0};
  /// What followed it.
  FamilyRefinement refinement = FamilyRefinement::kNotNeeded;
  /// The assessment after it, when a refinement was considered.
  std::optional<Verdict> verdict;
  /// The predicted time of the refinement's solves, when Refine gave a
  /// candidate.
  std::optional<Nanoseconds> refinement_predicted_time;
};

/**
 * @brief Everything charged to a request (R10).
 * @ingroup imce_engine
 */
struct FamilyCharges {
  /// The time charged to each phase, indexed by RunPhase.
  std::array<Nanoseconds, kRunPhases> phase_time{};
  /// The wall time: the `elapsed` of the last event.
  Nanoseconds wall_time{0};
  /// The work of every solve, failed ones included.
  FamilyWork solve_work;
  /// The work of every estimate.
  FamilyWork estimate_work;
  /// `solve_work` weighted with the descriptor's weights.
  double weighted_work = 0.0;
  /// Peak host memory, measured when the assessment starts.
  ByteAmount peak_memory = ByteAmount::Measured(0);
};

/**
 * @brief The record of a request of RunFamily().
 * @ingroup imce_engine
 */
struct FamilyRunResult {
  /// The searched set; empty if the request stopped before it.
  std::optional<FamilySelection> selection;
  /// The basis of the selection.
  FamilyBasis basis = FamilyBasis::kNone;
  /// The attempts.
  std::vector<FamilyAttempt> attempts;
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
  FamilyCharges charges;
};

/**
 * @brief Runs a request of a family (see the file description).
 * @param[in,out] family The family; RunFamily() calls its operations on
 *   its own thread.
 * @param[in] request The mode, the budget and the refinement limit.
 * @param[in] control The clock, the cancellation flag and the sink.
 * @return The record; kInvalidArgument, before any event, if the budget's
 *   wall time is not finite and positive or its memory is zero, the
 *   refinement limit is not in 1..kFamilyRefinementLimit, or the
 *   descriptor has more than kFamilyWorkCounters counters, a weight count
 *   different from its counter count or a weight not finite and
 *   non-negative; kInvalidArgument after `request_started` and its safe
 *   point (where RunOde()'s selection checks its targets) if there is no
 *   tolerance or a tolerance is not finite and positive; the family's
 *   refusal from `Candidates`, after `request_started`; kInternal if the
 *   family breaks its contract (a chosen, refined or started candidate out
 *   of range, inadmissible or without levels, a level out of range,
 *   estimates not one per target, estimates returned without every level
 *   of the attempt solved (R8), or an estimate that returns Ok after a
 *   failed FamilySolves::Require()), or if the clock goes back; kOverflow if a
 * work count or a time would overflow; an error a family operation returns; or
 * kAllocation.
 * @note Not thread-safe for one family or sink; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<FamilyRunResult> RunFamily(
    SolverFamily& family, const FamilyRequest& request,
    const FamilyControl& control) noexcept;

/**
 * @brief Options of the relaxation ODE family.
 * @ingroup imce_engine
 */
struct OdeFamilyOptions {
  /// The step observer of every solve (OdeContext::observer of solvers.ode).
  OdeStepObserver step_observer;
};

/**
 * @brief The values of one attempt of OdeFamily.
 * @ingroup imce_engine
 */
struct OdeFamilyAttempt {
  /// The realised work of the solve with N steps, if it was accepted.
  std::optional<OdeWorkCounts> coarse_work;
  /// The realised work of the solve with 2N steps, if it was accepted.
  std::optional<OdeWorkCounts> fine_work;
  /// The endpoint of the finer solution, if it was accepted.
  std::optional<double> endpoint;
  /// The finer solution at the observation times, if it was accepted with
  /// a `sampled_max` target.
  std::vector<double> samples;
};

/**
 * @brief The relaxation ODE as a solver family (see the file description).
 *
 * Its FamilyWork counters are, in order, the 12 counters of TimeWork
 * (`rhs_evaluations`, `jacobian_evaluations`, `steps`, `rejected_steps`,
 * `failed_steps`, then `algebra.residual_evaluations`,
 * `algebra.jacobian_evaluations`, `algebra.linear_solves`,
 * `algebra.linear_unknowns`, `algebra.newton_iterations`,
 * `algebra.nonlinear_solves`, `algebra.failed_nonlinear_solves`), the 4 of
 * ObserveWork (`observe.values_read`, `observe.samples`, `observe.calls`,
 * `observe.failed_calls`) and the 4 of EstimateWork (`estimate.observations`,
 * `estimate.observed_values`, `estimate.assessments`,
 * `estimate.unavailable`); the weights are OdeWorkWeights() on the
 * right-hand sides, the Jacobians and the linear solves and zero elsewhere,
 * so the weighted work is WeightedWork().
 * @ingroup imce_engine
 */
class OdeFamily final : public SolverFamily {
 public:
  /**
   * @brief Makes the family of a request, copying the cards and the
   *   request.
   * @param[in] cards The method cards.
   * @param[in] request The request; its budget and mode are given to
   *   RunFamily() in a FamilyRequest.
   * @param[in] options The step observer.
   * @return The family; kInvalidArgument if a `sampled_max` target has no
   *   observation time; kAllocation.
   * @note Thread-safe for distinct arguments; runs on the host only.
   */
  [[nodiscard]] static Result<std::unique_ptr<OdeFamily>> Create(
      std::span<const MethodCard> cards, const OdeRunRequest& request,
      const OdeFamilyOptions& options) noexcept;

  OdeFamily(const OdeFamily&) = delete;
  OdeFamily& operator=(const OdeFamily&) = delete;
  OdeFamily(OdeFamily&&) = delete;
  OdeFamily& operator=(OdeFamily&&) = delete;
  ~OdeFamily() override;

  /// @copydoc SolverFamily::Descriptor
  [[nodiscard]] FamilyDescriptor Descriptor() const noexcept override;
  /// @copydoc SolverFamily::Candidates
  [[nodiscard]] Status Candidates(FamilySelection& selection) noexcept override;
  /// @copydoc SolverFamily::Solve
  [[nodiscard]] Status Solve(std::size_t attempt, std::size_t candidate,
                             std::size_t level,
                             FamilySolveOutcome& outcome) noexcept override;
  /// @copydoc SolverFamily::Estimate
  [[nodiscard]] Status Estimate(std::size_t attempt, std::size_t candidate,
                                FamilySolves& solves,
                                std::vector<ErrorAssessment>& estimates,
                                FamilyWork& work) noexcept override;
  /// @copydoc SolverFamily::Refine
  [[nodiscard]] Result<std::optional<std::size_t>> Refine(
      std::size_t candidate,
      std::span<const ErrorAssessment> estimates) noexcept override;

  /**
   * @brief The selection of SelectOde(), once `Candidates` ran.
   * @return The selection, or none.
   */
  [[nodiscard]] const std::optional<OdeSelection>& selection() const noexcept;

  /**
   * @brief The values of each attempt that reached its estimate, by
   *   attempt index.
   * @return The values.
   */
  [[nodiscard]] std::span<const OdeFamilyAttempt> attempts() const noexcept;

 private:
  struct State;
  explicit OdeFamily(std::unique_ptr<State> state) noexcept;
  std::unique_ptr<State> state_;
};

/**
 * @brief RunOde() through the adapter: RunFamily() of an OdeFamily made
 *   for the request, its result as the result of RunOde().
 *
 * It reads the clock first, makes the family (copying the cards and the
 * request) and passes that reading as FamilyControl::start, so the copy is
 * charged as in RunOde(); the step observer of `control` is the family's.
 * @param[in] cards The method cards.
 * @param[in] request The request.
 * @param[in] control The clock, the cancellation flag, the sink and the
 *   step observer.
 * @return The OdeRunResult with the selection, the attempts (their works
 *   split back into TimeWork, ObserveWork and EstimateWork; the values of
 *   OdeFamily::attempts()), the retry decision of the first attempt, the
 *   events, state, evidence, verdicts and charges; the refusals of RunOde()
 *   (kInvalidArgument for the budget, before any reading of the clock, and
 *   for a `sampled_max` target without observation times; SelectOde()'s
 *   after `request_started`); kUnsupported if no candidate has a prediction
 *   and the run fell back to bounded refinement (RunOde() has no such
 *   result: use RunFamily()); the other errors of RunFamily().
 * @note Not thread-safe for one sink or step observer; runs on the host
 *   only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<OdeRunResult> RunOdeFamily(
    std::span<const MethodCard> cards, const OdeRunRequest& request,
    const RunControl& control) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_RUN_ADAPTER_H_
