// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/result.h
/**
 * @file
 * @brief Result<T>, the outcome of an operation that returns a value: the
 *   value, or a failed Status.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_CORE_RESULT_H_
#define IMCE_FOUNDATION_CORE_RESULT_H_

#include <concepts>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief Holds either one value of type `T` or one failed Status.
 *
 * A function that can fail and has a value to return declares `Result<T>`
 * and returns either the value or a failed Status; both convert implicitly.
 * Read the value only after checking ok(): reading the value of a failed
 * Result is a caller contract violation and aborts through
 * imce::AssertionFailure(), reporting the Status message (or the code name
 * when there is no message). The same holds for a failed Status that is in
 * fact OK.
 *
 * `T` may be move-only; Result is then move-only too. Copy and move follow
 * `T`. The Result owns its value; references returned by the accessors are
 * valid while the Result is alive and not assigned to.
 *
 * @tparam T Stored type; not a reference and not `void` (use Status).
 * @ingroup imce_foundation
 */
template <typename T>
class [[nodiscard]] Result {
  static_assert(!std::is_reference_v<T>, "Result<T> does not store references");
  static_assert(!std::is_void_v<T>, "Use Status for operations without values");

 public:
  // Value and failure conversions let a function return either directly.
  // NOLINTBEGIN(google-explicit-constructor)
  /**
   * @brief Constructs a successful Result holding a copy of `value`.
   * @param[in] value The value.
   * @ingroup imce_foundation
   */
  Result(const T& value)
    requires std::copy_constructible<T>
      : value_(value) {}

  /**
   * @brief Constructs a successful Result holding `value`, moved in.
   * @param[in] value The value.
   * @ingroup imce_foundation
   */
  Result(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>)
      : value_(std::move(value)) {}

  /**
   * @brief Constructs a failed Result.
   * @param[in] status The failure.
   * @pre `!status.ok()`; an OK Status aborts through
   *   imce::AssertionFailure().
   * @note Not available for `Result<Status>`: there a Status converts to the
   *   value, even a failed one; use Failure() for a failed
   *   `Result<Status>`.
   * @ingroup imce_foundation
   */
  Result(Status status)
    requires(!std::same_as<T, Status>)
      : status_(std::move(status)) {
    IMCE_ASSERT_MESSAGE(!status_.ok(),
                        "a failed Result requires a non-OK Status");
  }
  // NOLINTEND(google-explicit-constructor)

  /**
   * @brief Constructs a failed Result; the only way for `Result<Status>`.
   * @param[in] status The failure.
   * @return A failed Result holding `status`.
   * @pre `!status.ok()`; an OK Status aborts through
   *   imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  static Result Failure(Status status) {
    IMCE_ASSERT_MESSAGE(!status.ok(),
                        "a failed Result requires a non-OK Status");
    return Result(FailureTag{}, std::move(status));
  }

  /**
   * @brief Copies the value or the failure.
   * @ingroup imce_foundation
   */
  Result(const Result&) = default;
  /**
   * @brief Replaces this Result with a copy of `other`.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Result& operator=(const Result&) = default;
  /**
   * @brief Moves the value or the failure out of `other`.
   * @ingroup imce_foundation
   */
  Result(Result&&) noexcept(std::is_nothrow_move_constructible_v<T>) = default;
  /**
   * @brief Replaces this Result with the contents of `other`, moved.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Result& operator=(Result&&) noexcept(
      std::is_nothrow_move_constructible_v<T> &&
      std::is_nothrow_move_assignable_v<T>) = default;
  /**
   * @brief Destroys the value, if any.
   * @ingroup imce_foundation
   */
  ~Result() = default;

  /**
   * @brief Whether the Result holds a value.
   * @return `true` on success.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool ok() const noexcept { return value_.has_value(); }
  /**
   * @brief The failure, or an OK Status when the Result holds a value.
   * @return A reference valid while this Result is alive and unchanged.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Status& status() const noexcept { return status_; }

  /**
   * @brief The value.
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  [[nodiscard]] T& value() & { return CheckedValue(); }
  /**
   * @brief The value.
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  [[nodiscard]] const T& value() const& { return CheckedValue(); }
  /**
   * @brief The value, for moving out of a temporary Result.
   * @return An rvalue reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  [[nodiscard]] T&& value() && { return std::move(CheckedValue()); }

  /**
   * @brief The value; the same as value().
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T& operator*() & { return value(); }
  /**
   * @brief The value; the same as value().
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  const T& operator*() const& { return value(); }
  /**
   * @brief The value, for moving out of a temporary Result.
   * @return An rvalue reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T&& operator*() && { return std::move(*this).value(); }

  /**
   * @brief Member access to the value.
   * @return A pointer to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T* operator->() { return &CheckedValue(); }
  /**
   * @brief Member access to the value.
   * @return A pointer to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  const T* operator->() const { return &CheckedValue(); }

 private:
  struct FailureTag {};

  Result(FailureTag /*tag*/, Status status) : status_(std::move(status)) {}

  [[noreturn]] void FailMissingValue() const {
    const std::string_view diagnostic =
        status_.message().empty() ? ErrorCodeName(status_.code())
                                  : std::string_view(status_.message());
    AssertionFailure("ok()", __FILE__, __LINE__, diagnostic);
  }

  [[nodiscard]] T& CheckedValue() {
    if (!value_.has_value()) {
      FailMissingValue();
    }
    return *value_;
  }

  [[nodiscard]] const T& CheckedValue() const {
    if (!value_.has_value()) {
      FailMissingValue();
    }
    return *value_;
  }

  std::optional<T> value_;
  Status status_;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_RESULT_H_
