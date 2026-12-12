// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/types.h
/**
 * @file
 * @brief Index types and integer arithmetic that reports overflow instead of
 *   wrapping.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_CORE_TYPES_H_
#define IMCE_FOUNDATION_CORE_TYPES_H_

#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief Signed type of an element index; negative values are invalid as
 *   positions but valid as differences.
 * @ingroup imce_foundation
 */
using index_t = std::int64_t;
/**
 * @brief Signed type of an extent (number of elements along one dimension).
 * @ingroup imce_foundation
 */
using extent_t = std::int64_t;
/**
 * @brief Signed type of a stride, in elements; may be negative.
 * @ingroup imce_foundation
 */
using stride_t = std::int64_t;
/**
 * @brief Type of a rank (number of dimensions).
 * @ingroup imce_foundation
 */
using rank_t = std::uint32_t;

/**
 * @brief Extent marker for a dimension whose size is known only at run time.
 * @ingroup imce_foundation
 */
inline constexpr extent_t kDynamicExtent = -1;

/**
 * @brief An integer type other than `bool` and the character types
 *   (`char`, `wchar_t`, `char8_t`, `char16_t`, `char32_t`), without `const`
 *   or `volatile`, for which the checked operations are defined. (The
 *   operations return Result, which holds no `const` type.)
 * @ingroup imce_foundation
 */
template <typename T>
concept CheckedInteger =
    std::integral<T> && std::same_as<T, std::remove_cv_t<T>> &&
    !std::same_as<T, bool> && !std::same_as<T, char> &&
    !std::same_as<T, wchar_t> && !std::same_as<T, char8_t> &&
    !std::same_as<T, char16_t> && !std::same_as<T, char32_t>;

/**
 * @brief Converts `value` to `To` when it is representable there.
 *
 * @tparam To Destination integer type.
 * @tparam From Source integer type.
 * @param[in] value The value to convert.
 * @return The converted value, or ErrorCode::kOverflow when `value` is
 *   outside the range of `To`.
 * @note Thread-safe; does not throw. Allocates only for the message of a
 *   failure, which is dropped if the memory cannot be had (Status).
 * @ingroup imce_foundation
 */
template <CheckedInteger To, CheckedInteger From>
Result<To> CheckedCast(From value) noexcept {
  if (!std::in_range<To>(value)) {
    return Status(ErrorCode::kOverflow,
                  "integer conversion is outside the destination range");
  }
  return static_cast<To>(value);
}

/**
 * @brief Adds two integers of the same type without wrapping.
 *
 * @tparam T Integer type of the operands and the result.
 * @param[in] left First addend.
 * @param[in] right Second addend.
 * @return `left + right`, or ErrorCode::kOverflow when the exact sum is
 *   outside the range of `T`.
 * @note Thread-safe; does not throw. Allocates only for the message of a
 *   failure, which is dropped if the memory cannot be had (Status).
 * @ingroup imce_foundation
 */
template <CheckedInteger T>
Result<T> CheckedAdd(T left, T right) noexcept {
  constexpr T kMinimum = std::numeric_limits<T>::min();
  constexpr T kMaximum = std::numeric_limits<T>::max();
  if constexpr (std::is_unsigned_v<T>) {
    if (left > kMaximum - right) {
      return Status(ErrorCode::kOverflow, "integer addition overflow");
    }
  } else {
    if ((right > 0 && left > kMaximum - right) ||
        (right < 0 && left < kMinimum - right)) {
      return Status(ErrorCode::kOverflow, "integer addition overflow");
    }
  }
  return static_cast<T>(left + right);
}

/**
 * @brief Multiplies two integers of the same type without wrapping.
 *
 * @tparam T Integer type of the operands and the result.
 * @param[in] left First factor.
 * @param[in] right Second factor.
 * @return `left * right`, or ErrorCode::kOverflow when the exact product is
 *   outside the range of `T`.
 * @note Thread-safe; does not throw. Allocates only for the message of a
 *   failure, which is dropped if the memory cannot be had (Status).
 * @ingroup imce_foundation
 */
template <CheckedInteger T>
Result<T> CheckedMultiply(T left, T right) noexcept {
  constexpr T kMinimum = std::numeric_limits<T>::min();
  constexpr T kMaximum = std::numeric_limits<T>::max();
  if (left == 0 || right == 0) {
    return static_cast<T>(0);
  }
  if constexpr (std::is_unsigned_v<T>) {
    if (left > kMaximum / right) {
      return Status(ErrorCode::kOverflow, "integer multiplication overflow");
    }
  } else {
    if ((left == -1 && right == kMinimum) ||
        (right == -1 && left == kMinimum)) {
      return Status(ErrorCode::kOverflow, "integer multiplication overflow");
    }
    if (left > 0) {
      if ((right > 0 && left > kMaximum / right) ||
          (right < 0 && right < kMinimum / left)) {
        return Status(ErrorCode::kOverflow, "integer multiplication overflow");
      }
    } else {
      if ((right > 0 && left < kMinimum / right) ||
          (right < 0 && left < kMaximum / right)) {
        return Status(ErrorCode::kOverflow, "integer multiplication overflow");
      }
    }
  }
  return static_cast<T>(left * right);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_TYPES_H_
