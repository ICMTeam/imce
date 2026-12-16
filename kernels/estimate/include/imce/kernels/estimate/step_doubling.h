// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Global step doubling on the observation operator: an estimate of
 *   the error of the finer of two uniform solutions, or
 *   assessment_unavailable.
 * Written from docs/mathematics/error-and-cost.md (rules E1-E5). A method
 * of order @f$p@f$ is run twice over the whole interval, with @f$N@f$ and
 * @f$2N@f$ uniform steps, and each solution is observed: the observation
 * operator @f$O@f$ of the quantity of interest maps a solution to a vector
 * of @f$m@f$ values (an endpoint value, or the values at the observation
 * times, sampling and interpolation included). The estimator acts on these
 * observations, not on step nodes (E2):
 * @f[
 *   d = \max_i |O_N(u)_i - O_{2N}(u)_i|, \qquad
 *   \eta = s \, \frac{d}{2^p - 1},
 * @f]
 * an estimate of the error @f$\max_i |O_{2N}(u)_i - O(u_\text{exact})_i|@f$
 * of the finer solution, with a safety factor @f$s > 0@f$ set on a
 * calibration set disjoint from the cases it is used on (E3). The
 * difference is pointwise: two solutions with equal peaks but different
 * values give @f$d > 0@f$, never the difference of their maxima.
 *
 * Applicability (E1): the estimate assumes the asymptotic regime of a
 * stable method of known order. The caller states, from the method's
 * card, the order @f$p@f$ and whether its stability predicate holds at the
 * coarse and at the fine step. If @f$p < 1@f$ or either step is outside
 * the stability region, or an observation or the estimate is not finite,
 * the result is assessment_unavailable, which carries no number. A number
 * is an estimate under these hypotheses, not a bound: its effectivity is
 * measured per regime on independent cases (E3), and it says nothing about
 * other quantities of interest (E5).
 *
 * The observation operator is a callback that reports failure by its
 * Status and does not throw: the concept ObservationOperator requires it to
 * be nothrow-invocable (declared `noexcept`) with the number of steps as a
 * prvalue std::int64_t and the output as a const lvalue view
 * (docs/CODING_STANDARD.md section 3.8).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_STEP_DOUBLING_H_
#define IMCE_KERNELS_ESTIMATE_STEP_DOUBLING_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/work.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/work.h"

namespace imce {

/**
 * @brief An observation vector: @f$m@f$ values of a quantity of interest.
 * @ingroup imce_kernels
 */
using ObservationView = ArrayView<double, 1>;

/**
 * @brief An observation operator: `observe(steps, out)` solves with
 *   `steps` uniform steps, writes the @f$m@f$ observed values of that
 *   solution to `out` (host memory) and returns OK, or returns the failure.
 * It must be nothrow-invocable with exactly the argument types the
 * estimator passes: the steps as a prvalue std::int64_t and the output as a
 * const lvalue ObservationView.
 * @ingroup imce_kernels
 */
template <typename F>
concept ObservationOperator =
    std::is_nothrow_invocable_v<F&, std::int64_t, const ObservationView&> &&
    std::same_as<std::invoke_result_t<F&, std::int64_t, const ObservationView&>,
                 Status>;

/**
 * @brief Why an assessment carries no number.
 * @ingroup imce_kernels
 */
enum class UnavailableReason : std::uint8_t {
  /// The assessment is available (it has a number).
  kNone,
  /// Nothing was assessed (a default-constructed assessment).
  kNotAssessed,
  /// The method card states no order @f$p \ge 1@f$.
  kNoOrder,
  /// The stability predicate fails at the coarse step.
  kCoarseUnstable,
  /// The stability predicate fails at the fine step.
  kFineUnstable,
  /// An observed value is not finite.
  kNonFiniteObservation,
  /// The difference or the estimate is not finite.
  kNonFiniteEstimate,
};

/**
 * @brief The result of an estimator: a number, or assessment_unavailable
 *   with its reason and no number.
 * Made by Available() or Unavailable(); default-constructed, it is
 * unavailable with UnavailableReason::kNotAssessed.
 * @ingroup imce_kernels
 */
class ErrorAssessment {
 public:
  ErrorAssessment() noexcept = default;

  /**
   * @brief An available assessment.
   * @param[in] difference @f$d@f$.
   * @param[in] estimate @f$\eta@f$.
   * @return It.
   */
  [[nodiscard]] static ErrorAssessment Available(double difference,
                                                 double estimate) noexcept {
    ErrorAssessment made;
    made.reason_ = UnavailableReason::kNone;
    made.difference_ = difference;
    made.estimate_ = estimate;
    return made;
  }

  /**
   * @brief assessment_unavailable.
   * @param[in] reason Why; not UnavailableReason::kNone.
   * @return It, with no number.
   */
  [[nodiscard]] static ErrorAssessment Unavailable(
      UnavailableReason reason) noexcept {
    ErrorAssessment made;
    made.reason_ = (reason == UnavailableReason::kNone)
                       ? UnavailableReason::kNotAssessed
                       : reason;
    return made;
  }

  /// @brief Whether it has a number. @return True when available.
  [[nodiscard]] bool available() const noexcept {
    return reason_ == UnavailableReason::kNone;
  }
  /// @brief Why it has no number. @return UnavailableReason::kNone when
  ///   available.
  [[nodiscard]] UnavailableReason reason() const noexcept { return reason_; }
  /// @brief The estimate @f$\eta@f$. @return It, or nothing when
  ///   unavailable.
  [[nodiscard]] std::optional<double> estimate() const noexcept {
    return available() ? std::optional<double>(estimate_) : std::nullopt;
  }
  /// @brief The difference @f$d@f$ of the observations. @return It, or
  ///   nothing when unavailable.
  [[nodiscard]] std::optional<double> difference() const noexcept {
    return available() ? std::optional<double>(difference_) : std::nullopt;
  }

 private:
  double difference_ = 0.0;
  double estimate_ = 0.0;
  UnavailableReason reason_ = UnavailableReason::kNotAssessed;
};

/**
 * @brief The inputs of one step-doubling estimate.
 * @ingroup imce_kernels
 */
struct StepDoublingRequest {
  /// The order @f$p@f$ of the method, from its card; below 1 means no
  /// stated order (the estimator is then inapplicable). At most 52.
  int order = 0;
  /// @f$N \ge 1@f$, the steps of the coarse solution; the fine one takes
  /// @f$2N@f$.
  std::int64_t coarse_steps = 0;
  /// Whether the method's stability predicate holds at the coarse step.
  bool coarse_stable = false;
  /// Whether the method's stability predicate holds at the fine step.
  bool fine_stable = false;
  /// The safety factor @f$s@f$, finite and positive.
  double safety = 1.0;
};

class EstimateWorkspace;

namespace internal_estimate_step_doubling {
struct EstimateWorkspaceAccess;
}  // namespace internal_estimate_step_doubling

/**
 * @brief The memory of a step-doubling estimate for observations of
 *   @f$m@f$ values: the coarse and the fine observation, in host memory.
 * Move-only. Made by CreateEstimateWorkspace(). A default-constructed or
 * moved-from workspace holds no memory and the estimator refuses it. The
 * views coarse() and fine() refer to its memory: they are valid while the
 * workspace lives and is not moved from or assigned to.
 * @ingroup imce_kernels
 */
class EstimateWorkspace {
 public:
  EstimateWorkspace() noexcept = default;

  /// @brief @f$m@f$. @return The number of observed values.
  [[nodiscard]] extent_t values() const noexcept { return coarse_.size(); }
  /// @brief Whether it holds memory. @return False when default-constructed
  ///   or moved from.
  [[nodiscard]] bool holds_memory() const noexcept {
    return coarse_.size() > 0 && fine_.size() == coarse_.size();
  }
  /// @brief The coarse observation. @return A view of @f$m@f$ values.
  [[nodiscard]] ObservationView coarse() const noexcept {
    return coarse_.view();
  }
  /// @brief The fine observation. @return A view of @f$m@f$ values.
  [[nodiscard]] ObservationView fine() const noexcept { return fine_.view(); }

 private:
  friend struct internal_estimate_step_doubling::EstimateWorkspaceAccess;

  Array<double, 1> coarse_;
  Array<double, 1> fine_;
};

namespace internal_estimate_step_doubling {

/**
 * @brief Allocates the members of an EstimateWorkspace for
 *   CreateEstimateWorkspace().
 * @ingroup imce_kernels
 */
struct EstimateWorkspaceAccess {
  /**
   * @brief Allocates both observations of `made` in host memory.
   * @param[out] made A default-constructed workspace.
   * @param[in] values The extents of an observation, @f$m@f$.
   * @return OK, or the failure of an allocation.
   */
  static Status Allocate(EstimateWorkspace& made,
                         const Extents<1>& values) noexcept {
    Array<double, 1>* const members[] = {&made.coarse_, &made.fine_};
    for (Array<double, 1>* member : members) {
      Result<Array<double, 1>> array =
          CreateArray<double>(MemorySpace::kHost, values);
      if (!array.ok()) {
        return array.status();
      }
      *member = std::move(array).value();
    }
    return Status::Ok();
  }
};

/// The largest order accepted: @f$2^p - 1@f$ is exact for @f$p \le 52@f$.
inline constexpr int kLargestOrder = 52;

/**
 * @brief Whether a count has room for an amount.
 * @param[in] count The count.
 * @param[in] amount What would be added.
 * @return True when AddCount() would succeed.
 */
[[nodiscard]] constexpr bool HasRoom(std::uint64_t count,
                                     std::uint64_t amount) noexcept {
  return amount <= std::numeric_limits<std::uint64_t>::max() - count;
}

/**
 * @brief Whether every value of a host observation is finite.
 * @param[in] values The observation.
 * @return True when no value is NaN or infinite.
 */
[[nodiscard]] inline bool AllFinite(const ObservationView& values) noexcept {
  for (extent_t i = 0; i < values.size(); ++i) {
    if (!std::isfinite(values(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Records an unavailable assessment.
 * @param[in] reason Why.
 * @param[out] assessment Set to assessment_unavailable.
 * @param[in,out] work Its unavailable count is increased.
 * @return OK (the room in the count was checked before).
 */
[[nodiscard]] inline Status Unavailable(UnavailableReason reason,
                                        ErrorAssessment& assessment,
                                        EstimateWork& work) noexcept {
  const Status status = AddCount(work.unavailable, 1);
  if (status.ok()) {
    assessment = ErrorAssessment::Unavailable(reason);
  }
  return status;
}

/**
 * @brief An unsigned 128-bit integer as two 64-bit words, for the exact
 *   arithmetic of ScaledEstimate() (compiler extensions are off).
 */
struct Wide {
  /// The high word.
  std::uint64_t high = 0;
  /// The low word.
  std::uint64_t low = 0;
};

/**
 * @brief The exact product of two integers below @f$2^{53}@f$.
 * @param[in] a The first.
 * @param[in] b The second.
 * @return @f$a\,b < 2^{106}@f$.
 */
[[nodiscard]] constexpr Wide Multiply(std::uint64_t a,
                                      std::uint64_t b) noexcept {
  constexpr std::uint64_t kHalf = 0xFFFFFFFFU;
  const std::uint64_t a0 = a & kHalf;
  const std::uint64_t a1 = a >> 32U;
  const std::uint64_t b0 = b & kHalf;
  const std::uint64_t b1 = b >> 32U;
  // a1, b1 < 2^21: the cross terms and their sum stay below 2^54.
  const std::uint64_t low = a0 * b0;
  const std::uint64_t cross = (a0 * b1) + (a1 * b0) + (low >> 32U);
  return {(a1 * b1) + (cross >> 32U), (cross << 32U) | (low & kHalf)};
}

/**
 * @brief A shifted left by a few bits.
 * @param[in] value Below @f$2^{128 - bits}@f$.
 * @param[in] bits In [1, 63].
 * @return @f$value \cdot 2^{bits}@f$.
 */
[[nodiscard]] constexpr Wide ShiftLeft(const Wide& value,
                                       unsigned bits) noexcept {
  return {(value.high << bits) | (value.low >> (64U - bits)),
          value.low << bits};
}

/**
 * @brief The quotient and remainder of a division by a small divisor.
 * @param[in] value The dividend.
 * @param[in] divisor In @f$[1, 2^{52})@f$.
 * @param[out] remainder @f$value \bmod divisor@f$.
 * @return @f$\lfloor value / divisor \rfloor@f$.
 */
[[nodiscard]] constexpr Wide Divide(const Wide& value, std::uint64_t divisor,
                                    std::uint64_t& remainder) noexcept {
  // Long division by bytes: the partial remainder stays below 2^60.
  Wide quotient;
  std::uint64_t rest = 0;
  for (int byte = 15; byte >= 0; --byte) {
    const std::uint64_t word = (byte >= 8) ? value.high : value.low;
    const auto shift = static_cast<unsigned>((byte % 8) * 8);
    rest = (rest << 8U) | ((word >> shift) & 0xFFU);
    const std::uint64_t digit = rest / divisor;
    rest %= divisor;
    quotient = ShiftLeft(quotient, 8);
    quotient.low |= digit;
  }
  remainder = rest;
  return quotient;
}

/**
 * @brief The number of significant bits.
 * @param[in] value Not zero.
 * @return In [1, 128].
 */
[[nodiscard]] constexpr int BitLength(const Wide& value) noexcept {
  int bits = (value.high != 0) ? 128 : 64;
  std::uint64_t top = (value.high != 0) ? value.high : value.low;
  while ((top & (std::uint64_t{1} << 63U)) == 0) {
    top <<= 1U;
    --bits;
  }
  return bits;
}

/**
 * @brief Bits @f$[from, from + count)@f$ of a value.
 * @param[in] value The value.
 * @param[in] from In [0, 127].
 * @param[in] count In [1, 64], with @f$from + count \le 128@f$.
 * @return Those bits as an integer.
 */
[[nodiscard]] constexpr std::uint64_t Bits(const Wide& value, int from,
                                           int count) noexcept {
  std::uint64_t out = 0;
  for (int k = count - 1; k >= 0; --k) {
    const int bit = from + k;
    const std::uint64_t word = (bit >= 64) ? value.high : value.low;
    out = (out << 1U) | ((word >> static_cast<unsigned>(bit % 64)) & 1U);
  }
  return out;
}

/**
 * @brief @f$s\,d / (2^p - 1)@f$ rounded once to the nearest double, ties
 *   to even.
 * Exact integer arithmetic: with @f$s = S\,2^{e_s}@f$ and
 * @f$d = D\,2^{e_d}@f$ (@f$S, D@f$ the 53-bit integer significands), the
 * value is @f$(S D 2^3 / (2^p - 1))\,2^{e_s + e_d - 3}@f$; the product and
 * the quotient (at least 56 bits) with its remainder are exact, and the
 * quotient is rounded once to 53 bits, or to the subnormal spacing, with
 * the remainder deciding ties. So no intermediate result underflows or
 * overflows, the estimate is zero only where @f$d@f$ is zero or the exact
 * value is at most half the least subnormal (a tie at half goes to the
 * even zero), and it is infinite only where the exact value rounds above
 * the largest double.
 * @param[in] safety @f$s@f$, finite and positive.
 * @param[in] difference @f$d@f$, finite and not negative.
 * @param[in] order @f$1 \le p \le 52@f$.
 * @return The estimate.
 */
[[nodiscard]] inline double ScaledEstimate(double safety, double difference,
                                           int order) noexcept {
  if (difference == 0.0) {
    return 0.0;
  }
  int safety_exponent = 0;
  int difference_exponent = 0;
  // Integer significands in [2^52, 2^53).
  const auto safety_bits = static_cast<std::uint64_t>(
      std::ldexp(std::frexp(safety, &safety_exponent), 53));
  const auto difference_bits = static_cast<std::uint64_t>(
      std::ldexp(std::frexp(difference, &difference_exponent), 53));
  const std::uint64_t divisor =
      (std::uint64_t{1} << static_cast<unsigned>(order)) - 1U;
  // value = quotient-with-remainder * 2^scale, the quotient >= 2^55.
  std::uint64_t remainder = 0;
  const Wide quotient = Divide(
      ShiftLeft(Multiply(safety_bits, difference_bits), 3), divisor, remainder);
  const int scale = safety_exponent + difference_exponent - 106 - 3;
  const int bits = BitLength(quotient);
  // The result is kept * 2^quantum: 53 bits, or fewer where subnormal.
  const int quantum = std::max(scale + bits - 53, -1074);
  const int shift = quantum - scale;  // at least 3
  if (shift > bits) {
    // Below half the least subnormal.
    return 0.0;
  }
  // kept = quotient >> shift (at most 53 bits); the dropped bits decide.
  std::uint64_t kept =
      (shift >= bits) ? 0 : Bits(quotient, shift, bits - shift);
  const bool half = Bits(quotient, shift - 1, 1) != 0;
  bool below_half_rest = remainder != 0;
  for (int bit = 0; bit < shift - 1 && !below_half_rest; ++bit) {
    below_half_rest = Bits(quotient, bit, 1) != 0;
  }
  if (half && (below_half_rest || (kept & 1U) != 0)) {
    ++kept;
  }
  return std::ldexp(static_cast<double>(kept), quantum);
}

/**
 * @brief Checks a request before any observation.
 * @param[in] request The request.
 * @param[in] workspace The workspace.
 * @param[in] work The work, whose counts must have room for one estimate.
 * @return OK, or the refusal.
 */
[[nodiscard]] inline Status CheckRequest(const StepDoublingRequest& request,
                                         const EstimateWorkspace& workspace,
                                         const EstimateWork& work) noexcept {
  if (!workspace.holds_memory()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the estimate workspace holds no memory");
  }
  if (request.coarse_steps < 1 ||
      request.coarse_steps > std::numeric_limits<std::int64_t>::max() / 2) {
    return Status(ErrorCode::kInvalidArgument,
                  "the coarse steps must be at least 1 and doubling them "
                  "must not overflow");
  }
  if (request.order > kLargestOrder) {
    return Status(ErrorCode::kInvalidArgument, "the order must be at most 52");
  }
  if (!std::isfinite(request.safety) || !(request.safety > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the safety factor must be finite and positive");
  }
  const auto values = static_cast<std::uint64_t>(workspace.values());
  if (!HasRoom(work.observations, 2) ||
      !HasRoom(work.observed_values, values) ||
      !HasRoom(work.observed_values + values, values) ||
      !HasRoom(work.assessments, 1) || !HasRoom(work.unavailable, 1)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  return Status::Ok();
}

/**
 * @brief The steps as the observation operator receives them: a prvalue
 *   std::int64_t, the type the concept ObservationOperator checks.
 * @param[in] steps The steps.
 * @return A copy of them.
 */
[[nodiscard]] constexpr std::int64_t Prvalue(std::int64_t steps) noexcept {
  return steps;
}

/**
 * @brief Observes one resolution and charges it.
 * @param[in] observe The observation operator.
 * @param[in] steps The steps.
 * @param[in] out Where the observation goes.
 * @param[in,out] work The calls (always) and the values (on success).
 * @return OK, or the failure of the observation.
 */
template <typename Observe>
[[nodiscard]] Status ObserveCharged(Observe& observe, std::int64_t steps,
                                    const ObservationView& out,
                                    EstimateWork& work) noexcept {
  Status status = AddCount(work.observations, 1);
  if (!status.ok()) {
    return status;
  }
  status = observe(Prvalue(steps), std::as_const(out));
  if (!status.ok()) {
    return status;
  }
  return AddCount(work.observed_values, static_cast<std::uint64_t>(out.size()));
}

}  // namespace internal_estimate_step_doubling

/**
 * @brief Allocates an EstimateWorkspace.
 * @param[in] values @f$m \ge 1@f$, the number of observed values.
 * @return The workspace.
 * @retval ErrorCode::kShape `values` is below 1.
 * @retval ErrorCode::kAllocation memory could not be allocated.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<EstimateWorkspace> CreateEstimateWorkspace(
    extent_t values) noexcept {
  if (values < 1) {
    return Status(ErrorCode::kShape, "an observation has at least one value");
  }
  const Result<Extents<1>> extents = MakeExtents(values);
  if (!extents.ok()) {
    return extents.status();
  }
  EstimateWorkspace made;
  const Status status =
      internal_estimate_step_doubling::EstimateWorkspaceAccess::Allocate(
          made, *extents);
  if (!status.ok()) {
    return status;
  }
  return made;
}

/**
 * @brief Estimates the error of the fine solution by global step doubling
 *   on the observation operator, or returns assessment_unavailable.
 *
 * In order:
 * 1. Refusals, before any observation, with `assessment` and `work`
 *    unchanged: kInvalidArgument for a workspace without memory, steps
 *    below 1 or whose double overflows, an order above 52, or a safety
 *    factor that is not finite and positive; kOverflow when a work count
 *    could overflow.
 * 2. Applicability (E1), before any observation: an order below 1, or the
 *    stability predicate failing at the coarse or the fine step, gives
 *    assessment_unavailable (kNoOrder, kCoarseUnstable, kFineUnstable, in
 *    that order) and OK.
 * 3. `observe(N, coarse)`, then `observe(2N, fine)`. A failing call's
 *    Status is returned with `assessment` unchanged (the calls made are
 *    charged).
 * 4. A non-finite observed value gives assessment_unavailable
 *    (kNonFiniteObservation); a non-finite @f$d@f$ or @f$\eta@f$ gives
 *    kNonFiniteEstimate. Otherwise the assessment carries @f$d@f$ and
 *    @f$\eta = s\,d / (2^p - 1)@f$, computed without premature underflow
 *    or overflow, rounded once to nearest
 *    (internal_estimate_step_doubling::ScaledEstimate()).
 *
 * The request is copied on entry, so a callback that changes the caller's
 * request does not change this estimate. The callback must not move,
 * replace or destroy `workspace` (the observations are written through
 * views of it); it may read the observation it has written.
 *
 * Work: one observation per call made, @f$m@f$ observed values per
 * successful call, and one assessment or one unavailable per result.
 * @tparam Observe An ObservationOperator.
 * @param[in] requested The order, steps, stability and safety factor.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the two observations.
 * @param[out] assessment The result, when OK is returned.
 * @param[in,out] work The work charged.
 * @return OK with the assessment (available or not), or the refusal or the
 *   observation's failure.
 * @note Not thread-safe for one workspace; runs on the host only.
 * @ingroup imce_kernels
 */
template <typename Observe>
  requires ObservationOperator<Observe>
[[nodiscard]] Status EstimateStepDoubling(const StepDoublingRequest& requested,
                                          Observe& observe,
                                          const EstimateWorkspace& workspace,
                                          ErrorAssessment& assessment,
                                          EstimateWork& work) noexcept {
  namespace internal = internal_estimate_step_doubling;
  // A copy: the callback cannot change the request after the checks.
  const StepDoublingRequest request = requested;
  Status status = internal::CheckRequest(request, workspace, work);
  if (!status.ok()) {
    return status;
  }
  if (request.order < 1) {
    return internal::Unavailable(UnavailableReason::kNoOrder, assessment, work);
  }
  if (!request.coarse_stable) {
    return internal::Unavailable(UnavailableReason::kCoarseUnstable, assessment,
                                 work);
  }
  if (!request.fine_stable) {
    return internal::Unavailable(UnavailableReason::kFineUnstable, assessment,
                                 work);
  }
  const ObservationView coarse = workspace.coarse();
  const ObservationView fine = workspace.fine();
  status =
      internal::ObserveCharged(observe, request.coarse_steps, coarse, work);
  if (!status.ok()) {
    return status;
  }
  status =
      internal::ObserveCharged(observe, 2 * request.coarse_steps, fine, work);
  if (!status.ok()) {
    return status;
  }
  if (!internal::AllFinite(coarse) || !internal::AllFinite(fine)) {
    return internal::Unavailable(UnavailableReason::kNonFiniteObservation,
                                 assessment, work);
  }
  double difference = 0.0;
  for (extent_t i = 0; i < coarse.size(); ++i) {
    difference = std::fmax(difference, std::fabs(coarse(i) - fine(i)));
  }
  if (!std::isfinite(difference)) {
    return internal::Unavailable(UnavailableReason::kNonFiniteEstimate,
                                 assessment, work);
  }
  const double estimate =
      internal::ScaledEstimate(request.safety, difference, request.order);
  if (!std::isfinite(estimate)) {
    return internal::Unavailable(UnavailableReason::kNonFiniteEstimate,
                                 assessment, work);
  }
  status = AddCount(work.assessments, 1);
  if (status.ok()) {
    assessment = ErrorAssessment::Available(difference, estimate);
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_STEP_DOUBLING_H_
