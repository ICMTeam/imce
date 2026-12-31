// SPDX-License-Identifier: Apache-2.0
// Internal helpers of foundation/io/data shared by its sources: names,
// shortest round-trip numbers and decimal integers in text, and refusals.
#ifndef IMCE_FOUNDATION_IO_DATA_SRC_DATA_TEXT_H_
#define IMCE_FOUNDATION_IO_DATA_SRC_DATA_TEXT_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "imce/foundation/core/status.h"

namespace imce::internal_foundation_io_data {

/// The largest extent, size or count of this module, 2^62.
inline constexpr std::uint64_t kMaximumExtent = std::uint64_t{1} << 62U;

/// The longest name, in bytes.
inline constexpr std::size_t kMaximumNameBytes = 255;

/// Whether `name` is 1 to 255 bytes of A-Z a-z 0-9 _ . -.
[[nodiscard]] bool IsValidName(std::string_view name) noexcept;

/// Appends the shortest text that reads back as `value` (finite).
/// @pre `text` has capacity for 32 more bytes or allocation succeeds; the
///   caller catches std::bad_alloc.
void AppendDouble(std::string& text, double value);

/// Appends the decimal digits of `value`.
void AppendInteger(std::string& text, std::int64_t value);

/// The outcome of reading a number.
enum class NumberParse : std::uint8_t { kOk, kInvalid, kOutOfRange };

/// Reads `token` as a decimal number: an optional sign ('-', or '+' when
/// `allow_plus`), digits with an optional fraction (digits on at least one
/// side of the point when `allow_bare_point`, else on both), and an
/// optional exponent. kInvalid for any other text; kOutOfRange when
/// std::from_chars reports the value out of the range of double.
[[nodiscard]] NumberParse ParseDouble(std::string_view token, bool allow_plus,
                                      bool allow_bare_point,
                                      double& value) noexcept;

/// Reads `token` as unsigned decimal digits (at least one) no larger than
/// 2^63 - 1. kInvalid for other text, kOutOfRange for a larger value.
[[nodiscard]] NumberParse ParseUnsigned(std::string_view token,
                                        std::int64_t& value) noexcept;

/// Writes every byte of `bytes` to the file descriptor, retrying after
/// EINTR. Returns 0, or the `errno` value of the failure (EIO when a write
/// makes no progress).
[[nodiscard]] int WriteFully(int descriptor,
                             std::span<const std::byte> bytes) noexcept;

/// kIo with provider "system" and `error` as native code.
[[nodiscard]] Status SystemError(std::string_view message, int error) noexcept;

}  // namespace imce::internal_foundation_io_data

#endif  // IMCE_FOUNDATION_IO_DATA_SRC_DATA_TEXT_H_
