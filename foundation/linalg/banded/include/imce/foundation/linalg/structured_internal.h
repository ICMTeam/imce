// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Helpers shared by the structured direct solves of
 *   foundation/linalg/banded (banded.h, block_tridiagonal.h,
 *   cyclic_tridiagonal.h and batched_tridiagonal.h): checked size
 *   arithmetic, the test of a pivot and the status of a failed elimination.
 *   Internal: not part of the umbrella header.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_STRUCTURED_INTERNAL_H_
#define IMCE_FOUNDATION_LINALG_STRUCTURED_INTERNAL_H_

#include <limits>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/annotations.h"

namespace imce::internal_linalg {

/**
 * @brief @f$a b@f$ for nonnegative `a` and `b`, when it fits `extent_t`.
 * @param[in] a A nonnegative factor.
 * @param[in] b A nonnegative factor.
 * @param[out] product @f$a b@f$ when it fits; unchanged otherwise.
 * @return `true` when the product fits.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool MultiplyExtents(extent_t a, extent_t b,
                                          extent_t& product) noexcept {
  if (a != 0 && b > std::numeric_limits<extent_t>::max() / a) {
    return false;
  }
  product = a * b;
  return true;
}

/**
 * @brief @f$a + b@f$ for nonnegative `a` and `b`, when it fits `extent_t`.
 * @param[in] a A nonnegative term.
 * @param[in] b A nonnegative term.
 * @param[out] sum @f$a + b@f$ when it fits; unchanged otherwise.
 * @return `true` when the sum fits.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool AddExtents(extent_t a, extent_t b,
                                     extent_t& sum) noexcept {
  if (b > std::numeric_limits<extent_t>::max() - a) {
    return false;
  }
  sum = a + b;
  return true;
}

/**
 * @brief Whether an elimination may divide by `pivot`: it is neither zero
 *   nor infinite nor NaN. Callable on the host and on the device.
 * @param[in] pivot The pivot.
 * @return `true` for a nonzero finite pivot.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline bool IsUsablePivot(double pivot) noexcept {
  return pivot != 0.0 && IsFinite(pivot);
}

/**
 * @brief @f$a + b@f$ and its rounding error: `sum` is the rounded sum and
 *   `sum + error` equals @f$a + b@f$ exactly when nothing overflows
 *   (Knuth's TwoSum, with additions only). Callable on the host and on the
 *   device.
 * @param[in] a A term.
 * @param[in] b A term.
 * @param[out] sum The rounded sum.
 * @param[out] error The rounding error.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline void TwoSum(double a, double b, double& sum,
                                    double& error) noexcept {
  sum = a + b;
  const double b_part = sum - a;
  const double a_part = sum - b_part;
  error = (a - a_part) + (b - b_part);
}

/**
 * @brief @f$a + b + c@f$ with the rounding errors of the two additions
 *   added back (compensated summation): terms that cancel exactly give the
 *   remaining term exactly, whatever their order.
 * @param[in] a A term.
 * @param[in] b A term.
 * @param[in] c A term.
 * @return The compensated sum.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double SumOfThree(double a, double b,
                                          double c) noexcept {
  double first = 0.0;
  double first_error = 0.0;
  TwoSum(a, b, first, first_error);
  double second = 0.0;
  double second_error = 0.0;
  TwoSum(first, c, second, second_error);
  return second + (first_error + second_error);
}

/**
 * @brief The outcome code of one sequential elimination, as a `double`
 *   summed by ParallelReduce: no failure.
 * @ingroup imce_foundation
 */
inline constexpr double kSolved = 0.0;

/**
 * @brief The outcome code of an elimination that met a pivot that is zero
 *   or not finite.
 * @ingroup imce_foundation
 */
inline constexpr double kBadPivot = 1.0;

/**
 * @brief The outcome code of an elimination whose solution has an element
 *   that is not finite.
 * @ingroup imce_foundation
 */
inline constexpr double kNotFinite = 2.0;

/**
 * @brief The status of one elimination from its outcome code.
 * @param[in] outcome kSolved, kBadPivot or kNotFinite.
 * @return Status::Ok() for kSolved, otherwise ErrorCode::kNumerical with
 *   the reason.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status OutcomeStatus(double outcome) noexcept {
  if (outcome == kSolved) {
    return Status::Ok();
  }
  if (outcome == kBadPivot) {
    return Status(ErrorCode::kNumerical,
                  "the elimination met a pivot that is zero or not finite");
  }
  return Status(ErrorCode::kNumerical,
                "the computed solution has an element that is not finite");
}

}  // namespace imce::internal_linalg

#endif  // IMCE_FOUNDATION_LINALG_STRUCTURED_INTERNAL_H_
