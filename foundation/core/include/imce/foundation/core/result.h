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
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The types a Result can hold: object types (not references, not
 *   `void`) without `const` or `volatile`, other than `std::nullopt_t` and
 *   `std::in_place_t`, whose move construction and move assignment do not
 *   throw.
 * @tparam T The candidate type.
 * @ingroup imce_foundation
 */
template <typename T>
concept ResultValue =
    std::is_object_v<T> && std::same_as<T, std::remove_cv_t<T>> &&
    !std::same_as<T, std::nullopt_t> && !std::same_as<T, std::in_place_t> &&
    std::is_nothrow_move_constructible_v<T> &&
    std::is_nothrow_move_assignable_v<T>;

/**
 * @brief Holds either one value of type `T` or one failed Status.
 *
 * A function that can fail and has a value to return declares `Result<T>`
 * and returns either the value or a failed Status; both convert implicitly.
 * Read the value only after checking ok(): reading the value of a failed
 * Result is a caller contract violation and aborts through
 * imce::AssertionFailure(), reporting the Status message (or the code name
 * when there is no message). Constructing a failed Result from an OK Status
 * aborts the same way.
 *
 * No Result operation throws or allocates beyond what `T` does. Moves of
 * `T` must not throw (ResultValue). A Result is copyable only when copying
 * `T` does not throw either; otherwise it is move-only, and a copy of the
 * value is made explicitly, outside Result, where its failure is the
 * caller's to handle.
 *
 * The Result owns its value; references and pointers returned by the
 * accessors are valid while the Result is alive and not assigned to. Host
 * only. The Result itself is not synchronised: reading it (ok(), status(),
 * the const accessors) from several threads is safe, and a write to it
 * must not overlap any other access. What may be done concurrently with
 * the stored value itself is what `T`'s own contract allows.
 *
 * @tparam T Stored type, a ResultValue; use Status for operations without
 *   a value.
 * @ingroup imce_foundation
 */
template <typename T>
  requires ResultValue<T>
class [[nodiscard]] Result {
 public:
  /**
   * @brief Constructs a successful Result holding a copy of `value`.
   * @param[in] value The value.
   * @note Only for a `T` whose copy does not throw. A local variable
   *   returned by name is moved, not copied.
   * @ingroup imce_foundation
   */
  // Implicit, so that a function can return its value directly.
  // NOLINTNEXTLINE(google-explicit-constructor)
  Result(const T& value) noexcept
    requires std::is_nothrow_copy_constructible_v<T>
      : value_(value) {}

  /**
   * @brief Constructs a successful Result holding `value`, moved in.
   * @param[in] value The value.
   * @ingroup imce_foundation
   */
  // Implicit, so that a function can return its value directly.
  // NOLINTNEXTLINE(google-explicit-constructor)
  Result(T&& value) noexcept : value_(std::move(value)) {}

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
  // Implicit, so that a function can return its failure directly.
  // NOLINTNEXTLINE(google-explicit-constructor)
  Result(Status status) noexcept
    requires(!std::same_as<T, Status>)
      : status_(std::move(status)) {
    IMCE_ASSERT_MESSAGE(!status_.ok(),
                        "a failed Result requires a non-OK Status");
  }

  /**
   * @brief Constructs a failed Result; the only way for `Result<Status>`.
   * @param[in] status The failure.
   * @return A failed Result holding `status`.
   * @pre `!status.ok()`; an OK Status aborts through
   *   imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  static Result Failure(Status status) noexcept {
    IMCE_ASSERT_MESSAGE(!status.ok(),
                        "a failed Result requires a non-OK Status");
    return Result(FailureTag{}, std::move(status));
  }

  /**
   * @brief Copies the value or the failure.
   * @note Only for a `T` whose copy does not throw.
   * @ingroup imce_foundation
   */
  Result(const Result&) noexcept
    requires std::is_nothrow_copy_constructible_v<T>
  = default;
  /**
   * @brief Replaces this Result with a copy of `other`.
   * @return `*this`.
   * @note Only for a `T` whose copy construction and copy assignment do not
   *   throw.
   * @ingroup imce_foundation
   */
  Result& operator=(const Result&) noexcept
    requires(std::is_nothrow_copy_constructible_v<T> &&
             std::is_nothrow_copy_assignable_v<T>)
  = default;
  /**
   * @brief Moves the value out of `other`, or copies its failure.
   *
   * A failed `other` stays failed with the same Status (a Status copy
   * shares its diagnostics and does not throw). A successful `other` stays
   * successful and holds a moved-from value.
   * @param[in,out] other The Result to move from.
   * @ingroup imce_foundation
   */
  Result(Result&& other) noexcept
      : value_(std::move(other.value_)),
        // The Status is copied on purpose: a moved-from failure stays failed.
        // NOLINTNEXTLINE(performance-move-constructor-init)
        status_(other.status_) {}
  /**
   * @brief Replaces this Result with the contents of `other`, as the move
   *   constructor takes them; assigning a Result to itself changes nothing.
   * @param[in,out] other The Result to move from.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Result& operator=(Result&& other) noexcept {
    if (this != std::addressof(other)) {
      value_ = std::move(other.value_);
      status_ = other.status_;
    }
    return *this;
  }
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
  [[nodiscard]] T& value() & noexcept { return CheckedValue(); }
  /**
   * @brief The value.
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  [[nodiscard]] const T& value() const& noexcept { return CheckedValue(); }
  /**
   * @brief The value, for moving out of a temporary Result.
   * @return An rvalue reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  [[nodiscard]] T&& value() && noexcept { return std::move(CheckedValue()); }

  /**
   * @brief The value; the same as value().
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T& operator*() & noexcept { return value(); }
  /**
   * @brief The value; the same as value().
   * @return A reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  const T& operator*() const& noexcept { return value(); }
  /**
   * @brief The value, for moving out of a temporary Result.
   * @return An rvalue reference to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T&& operator*() && noexcept { return std::move(*this).value(); }

  /**
   * @brief Member access to the value.
   * @return A pointer to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  T* operator->() noexcept { return std::addressof(CheckedValue()); }
  /**
   * @brief Member access to the value.
   * @return A pointer to the stored value.
   * @pre ok(); otherwise aborts through imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  const T* operator->() const noexcept {
    return std::addressof(CheckedValue());
  }

 private:
  struct FailureTag {};

  Result(FailureTag /*tag*/, Status status) noexcept
      : status_(std::move(status)) {}

  [[noreturn]] void FailMissingValue() const noexcept {
    const std::string_view diagnostic = status_.message().empty()
                                            ? ErrorCodeName(status_.code())
                                            : status_.message();
    AssertionFailure("ok()", __FILE__, __LINE__, diagnostic);
  }

  [[nodiscard]] T& CheckedValue() noexcept {
    if (!value_.has_value()) {
      FailMissingValue();
    }
    return *value_;
  }

  [[nodiscard]] const T& CheckedValue() const noexcept {
    if (!value_.has_value()) {
      FailMissingValue();
    }
    return *value_;
  }

  std::optional<T> value_;
  Status status_;
};

/**
 * @brief Formats a Status for a log or a diagnostic.
 *
 * The form is `ok` for an OK Status, and otherwise
 * `<code name>[ [<provider>[:<native code>]]][: <message>]`, with
 * `[native:<native code>]` when there is a native code but no provider.
 * The text is for people; it is not a stable interface.
 * @param[in] status The Status to format.
 * @return The text, or a failed Result with ErrorCode::kAllocation when the
 *   string cannot be made: memory cannot be allocated, or the text would be
 *   longer than a `std::string` can hold.
 * @note Thread-safe for concurrent calls on the same Status.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> ToString(const Status& status) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_RESULT_H_
