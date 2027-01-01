// SPDX-License-Identifier: Apache-2.0
#include "data_text.h"

#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "imce/foundation/core/status.h"

namespace imce::internal_foundation_io_data {
namespace {

[[nodiscard]] bool IsDigit(char c) noexcept { return c >= '0' && c <= '9'; }

// Skips digits from `at`; returns how many there were.
std::size_t SkipDigits(std::string_view token, std::size_t& at) noexcept {
  const std::size_t start = at;
  while (at < token.size() && IsDigit(token[at])) {
    ++at;
  }
  return at - start;
}

// Whether `token` (sign already removed) has the form
// digits[.digits][(e|E)[+|-]digits].
bool HasNumberForm(std::string_view token, bool allow_bare_point) noexcept {
  std::size_t at = 0;
  const std::size_t integral = SkipDigits(token, at);
  std::size_t fraction = 0;
  bool point = false;
  if (at < token.size() && token[at] == '.') {
    point = true;
    ++at;
    fraction = SkipDigits(token, at);
  }
  if (allow_bare_point ? integral + fraction == 0
                       : integral == 0 || (point && fraction == 0)) {
    return false;
  }
  if (at < token.size() && (token[at] == 'e' || token[at] == 'E')) {
    ++at;
    if (at < token.size() && (token[at] == '+' || token[at] == '-')) {
      ++at;
    }
    if (SkipDigits(token, at) == 0) {
      return false;
    }
  }
  return at == token.size();
}

}  // namespace

bool IsValidName(std::string_view name) noexcept {
  if (name.empty() || name.size() > kMaximumNameBytes) {
    return false;
  }
  return std::all_of(name.begin(), name.end(), [](char c) {
    const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    return letter || IsDigit(c) || c == '_' || c == '.' || c == '-';
  });
}

void AppendDouble(std::string& text, double value) {
  std::array<char, 32> buffer{};
  const std::to_chars_result written =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  text.append(buffer.data(), written.ptr);
}

void AppendInteger(std::string& text, std::int64_t value) {
  std::array<char, 24> buffer{};
  const std::to_chars_result written =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  text.append(buffer.data(), written.ptr);
}

NumberParse ParseDouble(std::string_view token, bool allow_plus,
                        bool allow_bare_point, double& value) noexcept {
  std::string_view body = token;
  if (!body.empty() &&
      (body.front() == '-' || (allow_plus && body.front() == '+'))) {
    body.remove_prefix(1);
  }
  if (!HasNumberForm(body, allow_bare_point)) {
    return NumberParse::kInvalid;
  }
  // std::from_chars takes a leading '-' but not '+'.
  const std::string_view digits =
      !token.empty() && token.front() == '+' ? body : token;
  double parsed = 0.0;
  const std::from_chars_result read =
      std::from_chars(digits.data(), digits.data() + digits.size(), parsed);
  if (read.ec == std::errc::result_out_of_range) {
    return NumberParse::kOutOfRange;
  }
  if (read.ec != std::errc() || read.ptr != digits.data() + digits.size()) {
    return NumberParse::kInvalid;
  }
  value = parsed;
  return NumberParse::kOk;
}

NumberParse ParseUnsigned(std::string_view token,
                          std::int64_t& value) noexcept {
  if (token.empty()) {
    return NumberParse::kInvalid;
  }
  for (const char c : token) {
    if (!IsDigit(c)) {
      return NumberParse::kInvalid;
    }
  }
  std::int64_t parsed = 0;
  const std::from_chars_result read =
      std::from_chars(token.data(), token.data() + token.size(), parsed);
  if (read.ec == std::errc::result_out_of_range) {
    return NumberParse::kOutOfRange;
  }
  if (read.ec != std::errc() || read.ptr != token.data() + token.size()) {
    return NumberParse::kInvalid;
  }
  value = parsed;
  return NumberParse::kOk;
}

int WriteFully(int descriptor, std::span<const std::byte> bytes) noexcept {
  std::size_t done = 0;
  while (done < bytes.size()) {
    const ssize_t written =
        ::write(descriptor, bytes.data() + done, bytes.size() - done);
    if (written < 0) {
      if (errno == EINTR) {
        continue;
      }
      return errno;
    }
    if (written == 0) {
      return EIO;
    }
    done += static_cast<std::size_t>(written);
  }
  return 0;
}

Status SystemError(std::string_view message, int error) noexcept {
  return Status(ErrorCode::kIo, message, "system",
                static_cast<std::int64_t>(error));
}

}  // namespace imce::internal_foundation_io_data
