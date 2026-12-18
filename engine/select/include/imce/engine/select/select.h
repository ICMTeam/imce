// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.select: rule-based selection of a method and a number of
 *   uniform steps for the relaxation ODE, from a calibrated error rule and
 *   work weights fixed in advance (docs/mathematics/error-and-cost.md
 *   section 5).
 *
 * SelectOde() filters the method cards with FilterMethodCards() and, for
 * each admitted card whose estimator is one the selection relies on
 * (SelectionEstimators(): global step doubling, kernels.estimate's
 * `step_doubling`), considers every number of coarse steps N of the ladder
 * @f$N = b\,2^k@f$, @f$k = 0..k_{\max}@f$ (OdeRuleLadder()). A candidate
 * (card, N) stands for the solves with N and 2N steps that global step
 * doubling needs, the finer one delivered. For each it records:
 *
 * - whether the estimator applies at N (every condition of its
 *   applicability predicate, E1) and the card's stability holds at the
 *   coarse step (@f$r < r_{\max}@f$ with @f$r = (L/N)/\varepsilon@f$);
 * - the predicted estimate of each target's QoI (a prediction, which never
 *   establishes a target, R8):
 *   @f$\eta = s\,A(\varepsilon)\,F(\mathrm{regime}(r))\,(L/(2N))^p@f$, with
 *   s the estimator's safety factor, p the card's order and A, F the
 *   frozen constants of the card and QoI (OdeRuleConstants()): A at the
 *   calibrated scales, interpolated linearly in log-log between them, and
 *   F per regime of benchmark A (non-stiff @f$r < 1/4@f$, near one
 *   @f$1/4 \le r \le 4@f$, stiff @f$r > 4@f$);
 * - the predicted raw work of both solves (the card's counts per step;
 *   each nonlinear solve adds OdeRuleNewtonIterations() Newton
 *   iterations of one right-hand side, one Jacobian and one linear solve)
 *   and its weighted sum with the frozen weights (OdeWorkWeights()); the
 *   estimator's cost (the solve with 2N steps) counts (R10).
 *
 * The rule is calibrated only for the problem of benchmark A (interval
 * [0, 1], initial value 2, the scales between the smallest and largest
 * calibrated one, sampled maxima on its observation set): another problem
 * gets no prediction (SelectExclusion::kOutsideCalibration). The chosen
 * candidate is the one of least weighted work among those predicted to meet
 * every target (ties: the first in card order, then in increasing N); no
 * method switch is forced. No candidate predicted to meet the targets means
 * no choice: the request is not shown to be feasible in the searched set.
 *
 * The weights and constants are compiled in from
 * engine/select/calibration/ode_rule.json, written by fit_ode_rule.py from
 * the calibration split of benchmark A only, before any selection trial;
 * SelectOde() takes no weights or constants as arguments (WeightedWork()
 * takes weights only to evaluate a sum). The selection never reads a
 * reference (R9).
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_SELECT_SELECT_H_
#define IMCE_ENGINE_SELECT_SELECT_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"

namespace imce {

/**
 * @brief The quantity of interest of a target.
 * @ingroup imce_engine
 */
enum class SelectQoi : std::uint8_t {
  kEndpoint,    ///< `endpoint`: the state at the end of the interval.
  kSampledMax,  ///< `sampled_max`: the largest pointwise error on the
                ///< observation set.
};

/**
 * @brief The name of a QoI, for example `endpoint`.
 * @param[in] qoi A QoI.
 * @return The name; empty for a value outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view SelectQoiName(SelectQoi qoi) noexcept;

/**
 * @brief An absolute error target on one QoI.
 * @ingroup imce_engine
 */
struct SelectTarget {
  /// The QoI.
  SelectQoi qoi = SelectQoi::kEndpoint;
  /// The tolerance: finite and positive.
  double tolerance = 0.0;
};

/**
 * @brief The non-negative weights of the raw work counts, fixed in
 *   advance.
 * @ingroup imce_engine
 */
struct WorkWeights {
  /// Per right-hand side evaluation.
  double rhs_evaluations = 0.0;
  /// Per Jacobian evaluation.
  double jacobian_evaluations = 0.0;
  /// Per linear solve.
  double linear_solves = 0.0;
};

/**
 * @brief The raw deterministic work of uniform solves.
 * @ingroup imce_engine
 */
struct OdeWorkCounts {
  /// Steps taken.
  std::uint64_t steps = 0;
  /// Right-hand side evaluations (those of the Newton iterations
  /// included).
  std::uint64_t rhs_evaluations = 0;
  /// Jacobian evaluations.
  std::uint64_t jacobian_evaluations = 0;
  /// Nonlinear solves.
  std::uint64_t nonlinear_solves = 0;
  /// Newton iterations.
  std::uint64_t newton_iterations = 0;
  /// Linear solves.
  std::uint64_t linear_solves = 0;
};

/**
 * @brief The frozen work weights (engine/select/calibration/ode_rule.json).
 * @return The weights.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] WorkWeights OdeWorkWeights() noexcept;

/**
 * @brief Where the frozen weights come from, in words.
 * @return The source, as recorded in ode_rule.json.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view OdeWorkWeightsSource() noexcept;

/**
 * @brief The weighted work: the weighted sum of the right-hand sides,
 *   Jacobians and linear solves.
 * @param[in] counts The raw counts.
 * @param[in] weights The weights.
 * @return The weighted work, in double arithmetic.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] double WeightedWork(const OdeWorkCounts& counts,
                                  const WorkWeights& weights) noexcept;

/**
 * @brief The predicted Newton iterations per nonlinear solve.
 * @return The frozen number.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::uint64_t OdeRuleNewtonIterations() noexcept;

/**
 * @brief The ladder of coarse numbers of steps.
 * @ingroup imce_engine
 */
struct StepLadder {
  /// b: the first number of steps.
  std::uint64_t base = 0;
  /// @f$k_{\max}@f$: the ladder is @f$b\,2^k@f$, @f$k = 0..k_{\max}@f$.
  std::uint64_t k_max = 0;
};

/**
 * @brief The frozen ladder of coarse numbers of steps.
 * @return The ladder.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] StepLadder OdeRuleLadder() noexcept;

/**
 * @brief The predicted raw work of n uniform steps of a card.
 * @param[in] card The card.
 * @param[in] steps n.
 * @return n times the card's counts per step, each nonlinear solve with
 *   OdeRuleNewtonIterations() iterations of one right-hand side, one
 *   Jacobian and one linear solve; kOverflow if a count would exceed
 *   @f$2^{64}-1@f$.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<OdeWorkCounts> PredictOdeWork(
    const MethodCard& card, std::uint64_t steps) noexcept;

/**
 * @brief The number of regimes of benchmark A: non-stiff, near one, stiff.
 * @ingroup imce_engine
 */
inline constexpr std::size_t kSelectRegimes = 3;

/**
 * @brief The largest number of calibrated scales of one entry.
 * @ingroup imce_engine
 */
inline constexpr std::size_t kMaxRuleNodes = 8;

/**
 * @brief A regime factor that was not calibrated: no prediction.
 * @ingroup imce_engine
 */
inline constexpr double kNoFactor = -1.0;

/**
 * @brief The frozen constants of one card and QoI.
 * @ingroup imce_engine
 */
struct OdeRuleEntry {
  /// The card id.
  std::string_view card;
  /// The QoI.
  SelectQoi qoi = SelectQoi::kEndpoint;
  /// The order p the constants were fitted with.
  std::uint64_t order = 1;
  /// The number of calibrated scales.
  std::size_t nodes = 0;
  /// The calibrated scales @f$\varepsilon@f$, increasing, and A at each.
  std::array<std::array<double, 2>, kMaxRuleNodes> asymptotic{};
  /// F per regime (non-stiff, near one, stiff), or kNoFactor.
  std::array<double, kSelectRegimes> regime_factor{};
};

/**
 * @brief The frozen constants of the rule.
 * @return Every entry, in the order of ode_rule.json.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const OdeRuleEntry> OdeRuleConstants() noexcept;

/**
 * @brief The regime of a coarse step over the scale: 0 non-stiff
 *   (@f$r < 1/4@f$), 1 near one (@f$1/4 \le r \le 4@f$), 2 stiff.
 * @param[in] step_over_scale r.
 * @return The regime index; 2 for NaN.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::size_t SelectRegime(double step_over_scale) noexcept;

/**
 * @brief The estimators the selection relies on, by the names of
 *   kernels.estimate (research/interfaces/select.json).
 * @return `step_doubling`.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::span<const std::string_view> SelectionEstimators() noexcept;

/**
 * @brief The kernels.estimate name of a method card estimator id.
 * @param[in] card_estimator The id on the card (`global_step_doubling`).
 * @return The name in SelectionEstimators(), or empty if the selection
 *   does not rely on that estimator.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view SelectionEstimatorOf(
    std::string_view card_estimator) noexcept;

/**
 * @brief The request SelectOde() chooses for.
 * @ingroup imce_engine
 */
struct OdeSelectQuery {
  /// The model name (`relaxation`).
  std::string_view model;
  /// @f$\varepsilon@f$: finite and positive.
  double epsilon = 1.0;
  /// @f$t_0@f$: finite.
  double start = 0.0;
  /// @f$t_1 > t_0@f$, with @f$t_1 - t_0@f$ finite.
  double end = 1.0;
  /// @f$u_0@f$: finite.
  double initial_value = 2.0;
  /// The devices of the budget; at least one.
  std::span<const std::string_view> devices;
  /// The targets: at least one, each QoI at most once.
  std::span<const SelectTarget> targets;
};

/**
 * @brief Why a candidate is not predicted to meet the targets.
 * @ingroup imce_engine
 */
enum class SelectExclusion : std::uint8_t {
  kNone,                ///< Predicted to meet every target.
  kNotApplicable,       ///< `not_applicable`: the estimator's predicate
                        ///< fails at N (E1).
  kUnstable,            ///< `unstable`: the coarse step is not stable.
  kOutsideCalibration,  ///< `outside_calibration`: the rule has no
                        ///< prediction for this problem, card, QoI or
                        ///< regime.
  kPredictedMiss,       ///< `predicted_miss`: a predicted estimate exceeds
                        ///< its tolerance.
};

/**
 * @brief The name of an exclusion, for example `unstable`.
 * @param[in] exclusion An exclusion.
 * @return The name; empty for SelectExclusion::kNone and for a value
 *   outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view SelectExclusionName(
    SelectExclusion exclusion) noexcept;

/**
 * @brief One candidate: a card and a number of coarse steps.
 * @ingroup imce_engine
 */
struct OdeCandidate {
  /// The card id.
  std::string card;
  /// The index of the card in the cards given to SelectOde().
  std::size_t card_index = 0;
  /// The estimator it relies on (kernels.estimate's name).
  std::string estimator;
  /// N, the coarse number of steps (the finer solve has 2N).
  std::uint64_t coarse_steps = 0;
  /// The coarse step over the scale r.
  double step_over_scale = 0.0;
  /// The regime of r (SelectRegime()).
  std::size_t regime = 0;
  /// The predicted estimate per target, in the order of the targets; empty
  /// unless every target has a prediction.
  std::vector<double> predicted_estimates;
  /// The predicted raw work of both solves.
  OdeWorkCounts predicted_work;
  /// Its weighted sum with OdeWorkWeights().
  double weighted_work = 0.0;
  /// Why it is not predicted to meet the targets, or kNone.
  SelectExclusion exclusion = SelectExclusion::kNone;
};

/**
 * @brief The record of a selection.
 * @ingroup imce_engine
 */
struct OdeSelection {
  /// The decision on each card (FilterMethodCards()), in card order.
  std::vector<CardDecision> filter;
  /// Every candidate, by card order then increasing N.
  std::vector<OdeCandidate> candidates;
  /// The index of the chosen candidate; none if no candidate is predicted
  /// to meet every target.
  std::optional<std::size_t> chosen;
  /// The weights used.
  WorkWeights weights;
  /// Their source.
  std::string weights_source;
};

/**
 * @brief Chooses a card and a number of steps for a request (see the file
 *   description).
 * @param[in] cards The method cards.
 * @param[in] query The request.
 * @return The selection record; kInvalidArgument if the model is empty,
 *   epsilon is not finite and positive, the start, end or initial value is
 *   not finite, the end is not above the start or the length is not
 *   finite, there is no device or no target, a tolerance is not finite
 *   and positive, a QoI is repeated or outside its enumeration;
 *   kOverflow if the predicted work of a candidate overflows a count
 *   (PredictOdeWork()); or kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<OdeSelection> SelectOde(
    std::span<const MethodCard> cards, const OdeSelectQuery& query) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_SELECT_SELECT_H_
