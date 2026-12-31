// SPDX-License-Identifier: Apache-2.0
// UTF-8 checks shared by the profiler's name rule and the benchmark result
// file (not a public header).
#ifndef IMCE_FOUNDATION_METERING_PROFILE_SRC_UTF8_INTERNAL_H_
#define IMCE_FOUNDATION_METERING_PROFILE_SRC_UTF8_INTERNAL_H_

#include <cstddef>
#include <string_view>

namespace imce::internal_metering_utf8 {

// The length of the UTF-8 sequence that starts with `lead`, or 0 when
// `lead` cannot start one.
inline std::size_t SequenceLength(unsigned char lead) noexcept {
  if (lead < 0x80U) {
    return 1;
  }
  if (lead >= 0xC2U && lead <= 0xDFU) {
    return 2;
  }
  if (lead >= 0xE0U && lead <= 0xEFU) {
    return 3;
  }
  if (lead >= 0xF0U && lead <= 0xF4U) {
    return 4;
  }
  return 0;
}

// Whether the sequence of `length` bytes at `text[at]` is well-formed UTF-8
// (Unicode table 3-7: no overlong form, no surrogate, at most U+10FFFF).
inline bool WellFormedSequence(std::string_view text, std::size_t at,
                               std::size_t length) noexcept {
  if (text.size() - at < length) {
    return false;
  }
  const auto lead = static_cast<unsigned char>(text[at]);
  for (std::size_t k = 1; k < length; ++k) {
    const auto byte = static_cast<unsigned char>(text[at + k]);
    if (byte < 0x80U || byte > 0xBFU) {
      return false;
    }
  }
  if (length < 3) {
    return true;
  }
  const auto second = static_cast<unsigned char>(text[at + 1]);
  if (lead == 0xE0U) {
    return second >= 0xA0U;
  }
  if (lead == 0xEDU) {
    return second <= 0x9FU;
  }
  if (lead == 0xF0U) {
    return second >= 0x90U;
  }
  if (lead == 0xF4U) {
    return second <= 0x8FU;
  }
  return true;
}

}  // namespace imce::internal_metering_utf8

#endif  // IMCE_FOUNDATION_METERING_PROFILE_SRC_UTF8_INTERNAL_H_
