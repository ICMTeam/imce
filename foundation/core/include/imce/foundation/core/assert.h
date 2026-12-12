// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/contracts.h
/**
 * @file
 * @brief Named assertions: the single fatal path for a violated internal
 *   assumption or caller contract.
 *
 * A failure the caller can cause and must handle is returned as a `Status`
 * or `Result<T>`. An assertion is for what the documentation states as a
 * precondition the caller must meet, or for an internal assumption; when it
 * does not hold, the process reports the expression and location on standard
 * error and aborts. There is no handler to install and nothing is thrown, so
 * the behaviour is the same in every build and with exceptions disabled.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_CORE_ASSERT_H_
#define IMCE_FOUNDATION_CORE_ASSERT_H_

#include <string_view>

namespace imce {

/**
 * @brief Reports a failed assertion on standard error and aborts the
 *   process.
 *
 * Writes `IMCE assertion failed: <expression> at <file>:<line>`, followed by
 * `: <message>` when `message` is not empty, flushes standard error and calls
 * `std::abort()`. Null `expression` or `file` pointers are reported as
 * `<unknown expression>` and `<unknown file>`.
 *
 * @param[in] expression Text of the condition that failed; may be null.
 * @param[in] file Source file of the assertion; may be null.
 * @param[in] line Source line of the assertion.
 * @param[in] message Additional explanation; may be empty. Only read during
 *   the call.
 * @note Never returns. Safe to call from any thread; output of concurrent
 *   failures may interleave. Host only.
 * @ingroup imce_foundation
 */
[[noreturn]] void AssertionFailure(const char* expression, const char* file,
                                   int line,
                                   std::string_view message = {}) noexcept;

}  // namespace imce

/**
 * @brief Aborts through imce::AssertionFailure() when `condition` is false,
 *   in every build type.
 *
 * `condition` is evaluated exactly once.
 * @ingroup imce_foundation
 */
#define IMCE_ASSERT(condition)        \
  ((condition) ? static_cast<void>(0) \
               : ::imce::AssertionFailure(#condition, __FILE__, __LINE__))

/**
 * @brief As IMCE_ASSERT(), and adds `message` (convertible to
 *   `std::string_view`) to the report.
 *
 * `message` is evaluated only when the assertion fails.
 * @ingroup imce_foundation
 */
#define IMCE_ASSERT_MESSAGE(condition, message) \
  ((condition)                                  \
       ? static_cast<void>(0)                   \
       : ::imce::AssertionFailure(#condition, __FILE__, __LINE__, (message)))

#ifdef NDEBUG
/**
 * @brief As IMCE_ASSERT() in builds without `NDEBUG`; otherwise `condition`
 *   is not evaluated (it is still compiled, so a variable used only here is
 *   not reported as unused).
 * @ingroup imce_foundation
 */
#define IMCE_DEBUG_ASSERT(condition) \
  static_cast<void>(sizeof((condition) ? 1 : 0))
/**
 * @brief As IMCE_ASSERT_MESSAGE() in builds without `NDEBUG`; otherwise
 *   neither argument is evaluated.
 * @ingroup imce_foundation
 */
#define IMCE_DEBUG_ASSERT_MESSAGE(condition, message) \
  static_cast<void>(sizeof((condition) ? 1 : 0) + sizeof(message))
#else
#define IMCE_DEBUG_ASSERT(condition) IMCE_ASSERT(condition)
#define IMCE_DEBUG_ASSERT_MESSAGE(condition, message) \
  IMCE_ASSERT_MESSAGE(condition, message)
#endif

#endif  // IMCE_FOUNDATION_CORE_ASSERT_H_
