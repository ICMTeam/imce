// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.assess: the verdict of a request as a pure function of the
 *   realised run, the error evidence of each quantity of interest, its
 *   target and the budget.
 *
 * The six outcomes are those of docs/mathematics/error-and-cost.md
 * section 2 and of the run record contract 0.1.0. Assess() reads nothing
 * but its arguments: no clock, no file, no global state, and no reference
 * beyond a reference error the caller passes in benchmark mode (R9). A
 * target is judged only on the evidence given: an estimate that exceeds
 * the tolerance gives the finding QoiFinding::kEstimateExceeds, which says
 * that the estimate exceeds the tolerance, not that the true error does;
 * only a reference error, admitted in benchmark mode alone, gives
 * QoiFinding::kErrorExceeds. A failure, infeasibility or an exceeded budget
 * decides the outcome before the targets do (see Assess()).
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_ASSESS_ASSESS_H_
#define IMCE_ENGINE_ASSESS_ASSESS_H_

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The outcome of a request (error-and-cost.md section 2).
 * @ingroup imce_engine
 */
enum class Outcome : std::uint8_t {
  kTargetMet,              ///< `target_met`: every target is met on evidence.
  kTargetMissed,           ///< `target_missed`: evidence exceeds a target.
  kBudgetExceeded,         ///< `budget_exceeded`: the budget was exceeded.
  kInfeasible,             ///< `infeasible`: no candidate satisfies the
                           ///< stated constraints in the searched set.
  kAssessmentUnavailable,  ///< `assessment_unavailable`: a target could
                           ///< not be judged.
  kFailed,                 ///< `failed`: the request failed; see
                           ///< FailureReason.
};

/**
 * @brief Every outcome Assess() can return, in the order of the contract.
 * @return A view of static storage with the six outcomes.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const Outcome> AssessOutcomes() noexcept;

/**
 * @brief The contract name of an outcome, for example `target_met`.
 * @param[in] outcome An outcome.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view OutcomeName(Outcome outcome) noexcept;

/**
 * @brief Why a request failed: the `reason_code` of a `failed` outcome.
 * @ingroup imce_engine
 */
enum class FailureReason : std::uint8_t {
  kNone,            ///< No failure: the outcome is not `failed`.
  kCancelled,       ///< `cancelled`: the user cancelled the request.
  kInvalidRequest,  ///< `invalid_request`: the request was refused.
  kSolverFailure,   ///< `solver_failure`: the solver failed.
  kInternalError,   ///< `internal_error`: a defect of IMCE.
};

/**
 * @brief The contract name of a failure reason, for example `cancelled`.
 * @param[in] reason A failure reason.
 * @return The name; empty for FailureReason::kNone and for a value outside
 *   the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view FailureReasonName(FailureReason reason) noexcept;

/**
 * @brief The class of the error evidence of one quantity of interest
 *   (error-and-cost.md section 1).
 * @ingroup imce_engine
 */
enum class EvidenceClass : std::uint8_t {
  kPrediction,         ///< `Prediction`: never establishes a target.
  kIndicator,          ///< `Indicator`: never establishes a target.
  kPosteriorEstimate,  ///< `Posterior estimate`: "met according to the
                       ///< estimate".
  kCertifiedBound,     ///< `Certified bound`: an upper bound.
  kReferenceError,     ///< `Reference error`: benchmark mode only.
};

/**
 * @brief The contract name of an evidence class, for example
 *   `Posterior estimate`.
 * @param[in] evidence_class An evidence class.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view EvidenceClassName(
    EvidenceClass evidence_class) noexcept;

/**
 * @brief The mode of a request (problem specification contract 0.1.0).
 * @ingroup imce_engine
 */
enum class RequestMode : std::uint8_t {
  kNormal,     ///< A user request: no reference is admitted (R9).
  kBenchmark,  ///< A benchmark run: a reference error may judge a target.
};

/**
 * @brief How the request ended before it was assessed.
 * @ingroup imce_engine
 */
enum class RunState : std::uint8_t {
  kCompleted,        ///< A realised solve completed and was observed.
  kInfeasible,       ///< No candidate of the searched set was admissible,
                     ///< so none was chosen or run.
  kStoppedByBudget,  ///< An attempt was stopped by the budget.
  kCancelled,        ///< The user cancelled the request.
  kInvalidRequest,   ///< The request was refused as invalid.
  kSolverFailure,    ///< The solver failed.
  kInternalError,    ///< A defect of IMCE stopped the request.
};

/**
 * @brief The target and the error evidence of one quantity of interest.
 * @ingroup imce_engine
 */
struct QoiEvidence {
  /// The target: the tolerance on the error, finite and positive.
  double tolerance = 0.0;
  /// The class of the evidence.
  EvidenceClass evidence_class = EvidenceClass::kPosteriorEstimate;
  /// Whether the estimator's applicability predicate holds (E1).
  bool applicable = false;
  /// The error number (an estimate, a bound or a reference error): finite
  /// and non-negative when applicable, absent when not.
  std::optional<double> estimate;
};

/**
 * @brief The budget of a request (problem specification contract 0.1.0).
 * @ingroup imce_engine
 */
struct AssessBudget {
  /// Wall time allowed for the whole request, finite and positive.
  double wall_time_seconds = 0.0;
  /// Memory allowed, positive.
  std::uint64_t memory_bytes = 0;
};

/**
 * @brief The measured cost of the whole request (R10).
 * @ingroup imce_engine
 */
struct AssessMeasuredCost {
  /// Measured wall time of the whole request, finite and non-negative.
  double wall_time_seconds = 0.0;
  /// Measured host peak memory.
  std::uint64_t peak_memory_bytes = 0;
};

/**
 * @brief Everything a verdict depends on.
 * @ingroup imce_engine
 */
struct AssessmentInput {
  /// The mode of the request.
  RequestMode mode = RequestMode::kNormal;
  /// How the request ended.
  RunState state = RunState::kCompleted;
  /// The budget.
  AssessBudget budget;
  /// The measured cost of the whole request.
  AssessMeasuredCost measured;
  /// The target and evidence of each quantity of interest; at least one
  /// when the state is RunState::kCompleted.
  std::span<const QoiEvidence> qois;
};

/**
 * @brief What the evidence of one quantity of interest shows.
 * @ingroup imce_engine
 */
enum class QoiFinding : std::uint8_t {
  kMetByEstimate,    ///< A posterior estimate within the tolerance: met
                     ///< according to the estimate.
  kMetByBound,       ///< A certified bound within the tolerance.
  kMetByReference,   ///< A reference error within the tolerance.
  kEstimateExceeds,  ///< A posterior estimate exceeds the tolerance; the
                     ///< true error is not known to exceed it.
  kBoundExceeds,     ///< A certified bound exceeds the tolerance; the true
                     ///< error is not known to exceed it.
  kErrorExceeds,     ///< A reference error exceeds the tolerance: the true
                     ///< error exceeds it.
  kNotApplicable,    ///< The applicability predicate fails: no number (E1).
  kCannotEstablish,  ///< A prediction or an indicator: it never judges a
                     ///< target (R8).
  kNotAssessed,      ///< No realised solve to assess.
};

/**
 * @brief The judgement of one quantity of interest.
 * @ingroup imce_engine
 */
struct QoiVerdict {
  /// What the evidence shows.
  QoiFinding finding = QoiFinding::kNotAssessed;
  /// `met` of the run record: true or false when the evidence judges the
  /// target, absent when it does not.
  std::optional<bool> met;
};

/**
 * @brief The verdict of a request.
 * @ingroup imce_engine
 */
struct Verdict {
  /// The outcome.
  Outcome outcome = Outcome::kFailed;
  /// The failure reason; FailureReason::kNone unless the outcome is
  /// Outcome::kFailed.
  FailureReason reason = FailureReason::kNone;
};

/**
 * @brief Judges a request.
 *
 * Each quantity of interest of a completed run is judged on its evidence:
 * a prediction or an indicator gives QoiFinding::kCannotEstablish and no
 * `met`; a failed applicability predicate gives QoiFinding::kNotApplicable
 * and no `met`; otherwise `met` is `estimate <= tolerance` and the finding
 * names the evidence class. A run that did not complete gives
 * QoiFinding::kNotAssessed for every quantity of interest.
 *
 * The outcome is the first that applies:
 * 1. `failed` for RunState::kCancelled (reason `cancelled`),
 *    kInvalidRequest, kSolverFailure and kInternalError;
 * 2. `infeasible` for RunState::kInfeasible;
 * 3. `budget_exceeded` for RunState::kStoppedByBudget, or for a completed
 *    run whose measured wall time or peak memory exceeds the budget;
 * 4. `target_missed` if a quantity of interest has `met` false;
 * 5. `assessment_unavailable` if a quantity of interest has no `met`;
 * 6. `target_met` (every quantity of interest has `met` true).
 *
 * @param[in] input The run, the evidence, the targets and the budget.
 * @param[out] qoi_verdicts Receives the judgement of `input.qois[i]` in element
 *   `i`; its size must equal `input.qois.size()`.
 * @param[out] verdict Receives the verdict.
 * @return Ok; kInvalidArgument, with no output changed, if
 *   `qoi_verdicts` has another size, the mode or the state is outside its
 *   enumeration,
 *   a completed run has no quantity of interest, the budget is not finite
 *   and positive, the measured wall time is not finite and non-negative,
 *   or a quantity of interest has a tolerance that is not finite and
 *   positive, an evidence class outside the enumeration, an estimate
 *   when not applicable, no estimate or one that is not finite and
 *   non-negative when applicable, or a reference error in normal mode
 *   (R9).
 * @note Thread-safe for distinct outputs; runs on the host only; reads
 *   nothing but its arguments.
 * @ingroup imce_engine
 */
[[nodiscard]] Status Assess(const AssessmentInput& input,
                            std::span<QoiVerdict> qoi_verdicts,
                            Verdict& verdict) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_ASSESS_ASSESS_H_
