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
#include <memory>
#include <string>
#include <string_view>
#include <utility>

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
 * of these. Status is a value type: it changes after construction only by
 * assignment or by being moved from (which leaves it OK; moving a Status
 * onto itself changes nothing), and copies are independent.
 *
 * The message and the provider name are kept in one immutable block that
 * copies share, so copying, moving and assigning a Status do not allocate
 * and do not throw; a move transfers the source's share of the block. Only
 * the constructor allocates, and only when there is a message or a
 * provider: it copies them into the block, and if that fails, the Status
 * keeps its code and native code and has an empty message and provider.
 * Host only.
 * Concurrent reads and copies of one Status are safe; assigning to it must
 * not overlap any other access to it.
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
   * @brief Copies `other`; the copy shares its diagnostics block.
   * @param[in] other The Status to copy.
   * @ingroup imce_foundation
   */
  Status(const Status& other) noexcept = default;
  /**
   * @brief Replaces this Status with a copy of `other`.
   * @param[in] other The Status to copy.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Status& operator=(const Status& other) noexcept = default;
  /**
   * @brief Takes over the contents of `other`, which is left OK: code
   *   ErrorCode::kOk, native code 0, no diagnostics.
   * @param[in,out] other The Status to move from.
   * @ingroup imce_foundation
   */
  Status(Status&& other) noexcept
      : code_(std::exchange(other.code_, ErrorCode::kOk)),
        diagnostics_(std::move(other.diagnostics_)),
        native_code_(std::exchange(other.native_code_, 0)) {}
  /**
   * @brief Replaces this Status with the contents of `other`, which is left
   *   OK as by the move constructor. When `other` is this Status, nothing
   *   changes.
   * @param[in,out] other The Status to move from.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Status& operator=(Status&& other) noexcept {
    if (this != &other) {
      code_ = std::exchange(other.code_, ErrorCode::kOk);
      diagnostics_ = std::move(other.diagnostics_);
      native_code_ = std::exchange(other.native_code_, 0);
    }
    return *this;
  }
  /**
   * @brief Releases this Status's share of the diagnostics block.
   * @ingroup imce_foundation
   */
  ~Status() = default;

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
   * @note Does not throw. `message` and `provider` are copied; if the
   *   memory for the copies cannot be allocated, both are dropped and code
   *   and native code are kept.
   * @ingroup imce_foundation
   */
  explicit Status(ErrorCode code, std::string_view message = {},
                  std::string_view provider = {},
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
   * @brief The explanation; empty when none was given or kept.
   * @return A view of the diagnostics block. It stays valid while some
   *   Status still holds that block: this one until it is assigned to or
   *   moved from, a copy until the same happens to it, or a Status moved
   *   from either.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::string_view message() const noexcept {
    return diagnostics_ ? std::string_view(diagnostics_->message)
                        : std::string_view();
  }
  /**
   * @brief The name of the provider that failed; empty when none was given
   *   or kept.
   * @return A view of the diagnostics block. It stays valid while some
   *   Status still holds that block: this one until it is assigned to or
   *   moved from, a copy until the same happens to it, or a Status moved
   *   from either.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::string_view provider() const noexcept {
    return diagnostics_ ? std::string_view(diagnostics_->provider)
                        : std::string_view();
  }
  /**
   * @brief The provider's own error number; 0 when none was given.
   * @return The number passed at construction.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::int64_t native_code() const noexcept {
    return native_code_;
  }

 private:
  struct Diagnostics {
    std::string message;
    std::string provider;
  };

  ErrorCode code_ = ErrorCode::kOk;
  std::shared_ptr<const Diagnostics> diagnostics_;
  std::int64_t native_code_ = 0;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_STATUS_H_
