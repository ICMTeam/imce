// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/status.h
/**
 * @file
 * @brief Error codes and Status, the outcome of an operation that returns no
 *   value.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_CORE_STATUS_H_
#define IMCE_FOUNDATION_CORE_STATUS_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace imce {

/**
 * @brief Category of a failure, stable across releases.
 *
 * The numeric values are part of the interface: records and logs may store
 * them, so a value is never reused or renumbered. The message text that
 * accompanies a code is not stable.
 * @ingroup imce_foundation
 */
// The fixed 32-bit representation is part of the stored record format.
// NOLINTNEXTLINE(performance-enum-size)
enum class ErrorCode : std::uint32_t {
  kOk = 0,               ///< No failure.
  kInvalidArgument = 1,  ///< An argument is outside its documented domain.
  kShape = 2,            ///< Extents or ranks of operands do not agree.
  kIndex = 3,            ///< An index is outside its range.
  kOverflow = 4,         ///< An integer result does not fit its type.
  kInvalidState = 5,     ///< The object is not in a state that allows the call.
  kAllocation = 6,       ///< Memory could not be allocated.
  kMemoryAccess = 7,     ///< Memory is not accessible where it is used.
  kMemoryTransfer = 8,   ///< A copy between memory spaces failed.
  kUnsupported = 9,      ///< The operation is not implemented for this case.
  kUnavailable = 10,     ///< A required device or service is not present.
  kProvider = 11,        ///< A vendor or system library reported a failure.
  kNumerical = 12,       ///< A numerical method did not reach its result.
  kConfiguration = 13,   ///< A configuration value is missing or invalid.
  kIo = 14,              ///< Reading or writing a file or stream failed.
  kEndOfFile = 15,       ///< Input ended before the expected data.
  kEncoding = 16,        ///< Data is not in the expected encoding or format.
  kVersion = 17,         ///< Data has a version this build cannot read.
  kInternal = 18,        ///< A defect in IMCE; report it.
};

/**
 * @brief Returns the lower-case, hyphenated name of `code`, such as
 *   `"invalid-argument"`.
 *
 * @param[in] code Any value; a value that is not an enumerator gives
 *   `"unknown"`.
 * @return A view of a string literal, valid for the life of the program.
 * @note Thread-safe; does not allocate.
 * @ingroup imce_foundation
 */
[[nodiscard]] std::string_view ErrorCodeName(ErrorCode code) noexcept;

/**
 * @brief Outcome of an operation that returns no value: OK, or a failure
 *   category with diagnostics.
 *
 * A failed Status carries its ErrorCode and, optionally, a message for
 * people, the name of the provider that failed (for example a vendor
 * library) and that provider's own error number. An OK Status carries none
 * of these. Status is a value type: copies are independent. Host only. A
 * Status is not synchronised: concurrent reads are safe, assignment must not
 * overlap any other access. Copying a Status copies its strings, as copying
 * a `std::string` does.
 * @ingroup imce_foundation
 */
class [[nodiscard]] Status {
 public:
  /**
   * @brief Constructs an OK Status.
   * @ingroup imce_foundation
   */
  Status() noexcept = default;

  /**
   * @brief Constructs a Status with the given code and diagnostics.
   *
   * @param[in] code Failure category; ErrorCode::kOk only without
   *   diagnostics.
   * @param[in] message Explanation for people; not a stable interface.
   * @param[in] provider Name of the library or service that failed, if any.
   * @param[in] native_code The provider's own error number, if any.
   * @pre If `code` is ErrorCode::kOk, `message` and `provider` are empty and
   *   `native_code` is 0. A violation aborts through
   *   imce::AssertionFailure().
   * @ingroup imce_foundation
   */
  explicit Status(ErrorCode code, std::string message = {},
                  std::string provider = {},
                  std::int64_t native_code = 0) noexcept;

  /**
   * @brief Returns an OK Status; the same as `Status()`.
   * @return An OK Status.
   * @ingroup imce_foundation
   */
  static Status Ok() noexcept;

  /**
   * @brief Whether the code is ErrorCode::kOk.
   * @return `true` for an OK Status.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool ok() const noexcept { return code_ == ErrorCode::kOk; }
  /**
   * @brief The failure category.
   * @return ErrorCode::kOk for an OK Status.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ErrorCode code() const noexcept { return code_; }
  /**
   * @brief The explanation; empty when none was given.
   * @return A reference valid while this Status is alive and unchanged.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const std::string& message() const noexcept { return message_; }
  /**
   * @brief The name of the provider that failed; empty when none was given.
   * @return A reference valid while this Status is alive and unchanged.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const std::string& provider() const noexcept {
    return provider_;
  }
  /**
   * @brief The provider's own error number; 0 when none was given.
   * @return The number passed at construction.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::int64_t native_code() const noexcept {
    return native_code_;
  }

  /**
   * @brief Formats the Status for a log or a diagnostic.
   *
   * The form is `ok` for an OK Status, and otherwise
   * `<code name>[ [<provider>[:<native code>]]][: <message>]`, with
   * `[native:<native code>]` when there is a native code but no provider.
   * The text is for people; it is not a stable interface.
   * @return A new string.
   * @note Does not throw: if the string cannot be allocated, the process
   *   terminates through `std::terminate`, as it would in a build with
   *   exceptions disabled.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::string ToString() const noexcept;

 private:
  ErrorCode code_ = ErrorCode::kOk;
  std::string message_;
  std::string provider_;
  std::int64_t native_code_ = 0;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_STATUS_H_
