// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief engine.catalog: loading method cards (the method card contract of
 *   ADR 0005), and filtering them by their mathematical applicability to a
 *   request, with a recorded reason for every card filtered out.
 *
 * A card is accepted only when it is valid against the schema of its
 * version (foundation.records, ValidateContractDocument()), so a version
 * this build does not implement is refused, and it meets these semantic
 * rules, each reported as a field-level RecordViolation:
 *
 * - `representable` at the number: a number is a finite double and, if
 *   not zero, not zero as a double; an integer is at most
 *   @f$2^{64}-1@f$;
 * - `unique` at `/estimators/<k>/id`: no earlier estimator has the same
 *   id;
 * - `unique` at `/estimators/<k>/applicability/<j>/id`: no earlier
 *   condition of the predicate has the same id;
 * - `differs_from_order` at `/step_control/embedded_order`: the embedded
 *   order differs from the order.
 *
 * FilterMethodCards() decides, for each card, whether it applies to a
 * request described by a CardQuery. The first of these reasons that holds
 * filters it out:
 *
 * 1. CardFilterReason::kModel: the card does not list the query's model;
 * 2. CardFilterReason::kDevice: no device of the card is in the query's
 *    devices (the budget);
 * 3. CardFilterReason::kNoTargetEvidence: no estimator of the card is of
 *    a class that can establish a target, a `Posterior estimate` or a
 *    `Certified bound` (R8; a reference error comes from a benchmark
 *    driver, never from a method, R9);
 * 4. CardFilterReason::kNoApplicableEstimator: no such estimator has an
 *    applicability predicate (E1) that holds for any uniform number of
 *    steps n in @f$[1, 2^{53}]@f$ on the query's interval, where the step
 *    over the scale is StepOverScale().
 *
 * Each condition compares its quantity with the exact value of the
 * condition as written, not with its nearest double (ADR 0005: a reader
 * decides from the number's text where a double would change the
 * decision).
 *
 * Stability is not a filter: the step over the scale of a conditionally
 * stable method falls below its limit for enough steps, and the choice of
 * the steps belongs to engine.select.
 *
 * The card structures are values: copying one copies every field
 * (CODING_STANDARD 3.9); CatalogViolation is move-only, as RecordViolation
 * is.
 *
 * No function throws. A failed allocation is reported as
 * ErrorCode::kAllocation.
 * @ingroup imce_engine
 */
#ifndef IMCE_ENGINE_CATALOG_CATALOG_H_
#define IMCE_ENGINE_CATALOG_CATALOG_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {

/**
 * @brief The largest number of uniform steps the applicability filter
 *   considers, @f$2^{53}@f$: every step count up to it is exact as a
 *   double.
 * @ingroup imce_engine
 */
inline constexpr std::uint64_t kMaxUniformSteps = std::uint64_t{1} << 53U;

/**
 * @brief The largest method card file LoadMethodCatalog() reads, 1 MiB.
 * @ingroup imce_engine
 */
inline constexpr std::size_t kMaxMethodCardBytes = std::size_t{1} << 20U;

/**
 * @brief The quantity a condition of an applicability predicate is about.
 * @ingroup imce_engine
 */
enum class PredicateQuantity : std::uint8_t {
  kStepOverScale,  ///< `step_over_scale`: the step over the scale.
  kSteps,          ///< `steps`: the number of steps.
};

/**
 * @brief The relation of a condition: quantity relation value.
 * @ingroup imce_engine
 */
enum class PredicateRelation : std::uint8_t {
  kLt,  ///< `lt`: less than.
  kLe,  ///< `le`: less than or equal.
  kGe,  ///< `ge`: greater than or equal.
  kGt,  ///< `gt`: greater than.
};

/**
 * @brief One condition of an applicability predicate.
 * @ingroup imce_engine
 */
struct CardPredicate {
  /// The id, unique in its predicate.
  std::string id;
  /// The quantity.
  PredicateQuantity quantity = PredicateQuantity::kSteps;
  /// The relation.
  PredicateRelation relation = PredicateRelation::kGe;
  /// The value as the nearest double: finite.
  double value = 0.0;
  /// The sign of the exact value as written minus `value`: -1, 0 or 1;
  /// 0 when `value` is exact. PredicateHolds() uses it to compare with
  /// the exact value.
  std::int8_t rounding = 0;
};

/**
 * @brief A global error estimator of a method card.
 * @ingroup imce_engine
 */
struct CardEstimator {
  /// The id, unique in its card.
  std::string id;
  /// The evidence class, as the contract spells it (for example
  /// `Posterior estimate`).
  std::string evidence_class;
  /// The applicability predicate: every condition must hold (E1).
  std::vector<CardPredicate> applicability;
  /// The safety factor: finite, at least 1 (E3).
  double safety_factor = 1.0;
};

/**
 * @brief The deterministic work of one accepted step.
 * @ingroup imce_engine
 */
struct CardWork {
  /// Right-hand side evaluations.
  std::uint64_t rhs_evaluations = 0;
  /// Jacobian evaluations.
  std::uint64_t jacobian_evaluations = 0;
  /// Nonlinear solves.
  std::uint64_t nonlinear_solves = 0;
};

/**
 * @brief A validated method card.
 * @ingroup imce_engine
 */
struct MethodCard {
  /// The contract version of the card.
  std::string version;
  /// The id.
  std::string id;
  /// The name.
  std::string name;
  /// The models it applies to, in the card's order.
  std::vector<std::string> models;
  /// Whether the scheme is implicit.
  bool implicit = false;
  /// The order: at least 1.
  std::uint64_t order = 1;
  /// The largest stable step over the scale of a conditionally stable
  /// method; absent when the method is unconditionally stable.
  std::optional<double> max_step_over_scale;
  /// The order of the embedded difference used for local step control
  /// only (E5); absent without step control.
  std::optional<std::uint64_t> embedded_order;
  /// The work of one accepted step.
  CardWork work_per_step;
  /// The estimators, in the card's order; at least one.
  std::vector<CardEstimator> estimators;
  /// The devices it runs on, in the card's order.
  std::vector<std::string> devices;
};

/**
 * @brief Validates a method card document and takes its fields.
 * @param[in] document The document.
 * @param[out] violations If not null, set to every field-level reason the
 *   card is refused for (empty when it is accepted).
 * @return The card; kVersion if the document names a contract version
 *   this build does not implement; kInvalidArgument if it is not a method
 *   card, breaks its schema or breaks a semantic rule (see the file
 *   description), with the first violation as the message; or
 *   kAllocation.
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<MethodCard> NormaliseMethodCard(
    const RecordValue& document,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

/**
 * @brief Reads a method card from its text.
 * @param[in] text The text, UTF-8.
 * @param[out] violations If not null, set to every field-level reason the
 *   card is refused for. Unreadable text gives one violation with the
 *   empty pointer and the keyword `readable`.
 * @return The card; kEncoding for text ReadRecordText() refuses; or the
 *   failures of NormaliseMethodCard().
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<MethodCard> ReadMethodCard(
    std::string_view text,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

/**
 * @brief A reason a catalog is refused: a violation and the file it is in.
 * @ingroup imce_engine
 */
struct CatalogViolation {
  /// The file name, relative to the catalog directory; empty for the
  /// catalog as a whole.
  std::string file;
  /// The violation.
  RecordViolation violation;
};

/**
 * @brief Loads the method cards of a directory.
 *
 * Reads every regular file whose name ends in `.json` directly in
 * `directory` (not below it), in increasing byte order of the names, each
 * of at most kMaxMethodCardBytes bytes, with ReadMethodCard(). A card
 * whose id an earlier file already has is refused with the violation
 * `/id` `unique`; a directory with no card file is refused with the
 * violation of the empty pointer and the keyword `nonempty`.
 * @param[in] directory The catalog directory.
 * @param[out] violations If not null, set to every reason the catalog is
 *   refused for (empty when it is accepted).
 * @return The cards sorted by id; kIo if the directory cannot be read, or
 *   if the type of a `.json` entry or a file cannot be read or a file is
 *   larger than kMaxMethodCardBytes (with a violation of the keyword
 *   `readable` for that file); kVersion if a card names a
 *   version this build does not implement and no card is refused for
 *   another reason; kInvalidArgument for any other refusal; or
 *   kAllocation.
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::vector<MethodCard>> LoadMethodCatalog(
    const std::filesystem::path& directory,
    std::vector<CatalogViolation>* violations = nullptr) noexcept;

/**
 * @brief The step over the scale of n uniform steps on an interval:
 *   @f$(L / n) / \varepsilon@f$ in double arithmetic.
 *
 * For fixed L and @f$\varepsilon@f$ it does not increase as n increases
 * (each operation is correctly rounded, so monotone).
 * @param[in] interval_length L: finite and positive.
 * @param[in] epsilon @f$\varepsilon@f$: finite and positive.
 * @param[in] steps n: at least 1.
 * @return The step over the scale.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] double StepOverScale(double interval_length, double epsilon,
                                   std::uint64_t steps) noexcept;

/**
 * @brief Whether one condition holds, comparing the quantity, a double,
 *   with the exact value of the condition (`value` and `rounding`), so a
 *   value that rounds to a double is not mistaken for it (ADR 0005).
 * @param[in] predicate The condition.
 * @param[in] steps The number of steps, compared as a double (exact up to
 *   @f$2^{53}@f$).
 * @param[in] step_over_scale The step over the scale.
 * @return Whether `quantity relation value` holds; false for a quantity,
 *   relation or rounding outside its range.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] bool PredicateHolds(const CardPredicate& predicate,
                                  std::uint64_t steps,
                                  double step_over_scale) noexcept;

/**
 * @brief The smallest uniform number of steps at which every condition of
 *   an estimator's applicability predicate holds.
 * @param[in] estimator The estimator.
 * @param[in] interval_length L: finite and positive.
 * @param[in] epsilon @f$\varepsilon@f$: finite and positive.
 * @return The smallest n from 1 to kMaxUniformSteps at which every
 *   condition holds with the step over the scale StepOverScale(L,
 *   @f$\varepsilon@f$, n); nothing if there is none, or if L or
 *   @f$\varepsilon@f$ is not finite and positive.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::optional<std::uint64_t> FirstApplicableSteps(
    const CardEstimator& estimator, double interval_length,
    double epsilon) noexcept;

/**
 * @brief What FilterMethodCards() needs to know of a request.
 * @ingroup imce_engine
 */
struct CardQuery {
  /// The model name, as the contract spells it (`relaxation`).
  std::string_view model;
  /// The scale of the model, @f$\varepsilon@f$: finite and positive.
  double epsilon = 1.0;
  /// The length of the interval: finite and positive.
  double interval_length = 1.0;
  /// The devices of the budget, as the contract spells them; at least one.
  std::span<const std::string_view> devices;
};

/**
 * @brief Why a card was filtered out (see the file description).
 * @ingroup imce_engine
 */
enum class CardFilterReason : std::uint8_t {
  kAdmitted,               ///< Not filtered out.
  kModel,                  ///< `model`: the model is not listed.
  kDevice,                 ///< `device`: no device of the budget.
  kNoTargetEvidence,       ///< `no_target_evidence`: no estimator can
                           ///< establish a target.
  kNoApplicableEstimator,  ///< `no_applicable_estimator`: no such
                           ///< estimator's predicate can hold.
};

/**
 * @brief The name of a reason, for example `model`.
 * @param[in] reason A reason.
 * @return The name; empty for CardFilterReason::kAdmitted and for a value
 *   outside the enumeration.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] std::string_view CardFilterReasonName(
    CardFilterReason reason) noexcept;

/**
 * @brief The decision on one card.
 * @ingroup imce_engine
 */
struct CardDecision {
  /// The id of the card.
  std::string card;
  /// Why it was filtered out, or CardFilterReason::kAdmitted.
  CardFilterReason reason = CardFilterReason::kAdmitted;
  /// The recorded reason in words, naming what failed; empty when
  /// admitted.
  std::string explanation;
  /// For an admitted card, the smallest uniform number of steps at which
  /// one of its estimators that can establish a target applies.
  std::optional<std::uint64_t> first_applicable_steps;
};

/**
 * @brief Decides for each card whether it applies to a request.
 * @param[in] cards The cards.
 * @param[in] query The request.
 * @return One decision per card, in the order of `cards`;
 *   kInvalidArgument if the model is empty, epsilon or the interval length
 *   is not finite and positive, or there is no device; or kAllocation.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_engine
 */
[[nodiscard]] Result<std::vector<CardDecision>> FilterMethodCards(
    std::span<const MethodCard> cards, const CardQuery& query) noexcept;

}  // namespace imce

#endif  // IMCE_ENGINE_CATALOG_CATALOG_H_
