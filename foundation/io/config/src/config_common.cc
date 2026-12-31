// SPDX-License-Identifier: Apache-2.0
// UTF-8 checks, key grammar, number tokens and their conversion, value
// checks, refusals and the commit of staged changes (config_internal.h).
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "config_internal.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"
#include "imce/foundation/io/json.h"

namespace imce::internal_foundation_io_config {
namespace {

// The length of the UTF-8 character starting at text[i], or 0 when the
// bytes there are not a well-formed character.
std::size_t CharacterLength(std::string_view text, std::size_t i) noexcept {
  const auto byte = [&](std::size_t k) {
    return static_cast<unsigned char>(text[k]);
  };
  const unsigned char lead = byte(i);
  if (lead < 0x80U) {
    return 1;
  }
  std::size_t length = 0;
  unsigned char low = 0x80U;  // range of the second byte.
  unsigned char high = 0xBFU;
  if (lead >= 0xC2U && lead <= 0xDFU) {
    length = 2;
  } else if (lead >= 0xE0U && lead <= 0xEFU) {
    length = 3;
    low = lead == 0xE0U ? 0xA0U : 0x80U;   // no overlong forms.
    high = lead == 0xEDU ? 0x9FU : 0xBFU;  // no surrogates.
  } else if (lead >= 0xF0U && lead <= 0xF4U) {
    length = 4;
    low = lead == 0xF0U ? 0x90U : 0x80U;   // no overlong forms.
    high = lead == 0xF4U ? 0x8FU : 0xBFU;  // nothing above U+10FFFF.
  } else {
    return 0;
  }
  if (text.size() - i < length) {
    return 0;
  }
  if (byte(i + 1) < low || byte(i + 1) > high) {
    return 0;
  }
  for (std::size_t k = 2; k < length; ++k) {
    if (byte(i + k) < 0x80U || byte(i + k) > 0xBFU) {
      return 0;
    }
  }
  return length;
}

bool IsDigit(char c) noexcept { return c >= '0' && c <= '9'; }

// Scans 1*digit at text[i...]; returns the end or npos when none.
std::size_t ScanDigits(std::string_view text, std::size_t i) noexcept {
  const std::size_t begin = i;
  while (i < text.size() && IsDigit(text[i])) {
    ++i;
  }
  return i == begin ? std::string_view::npos : i;
}

// Appends text as a JSON string; on an encoding failure (not reached for
// valid UTF-8) appends "?".
void AppendJsonString(std::string_view text, std::string& out) {
  Result<Json> json = MakeJsonString(text);
  if (json.ok()) {
    Result<std::string> written = WriteJson(*json);
    if (written.ok()) {
      out += *written;
      return;
    }
    if (written.status().code() == ErrorCode::kAllocation) {
      throw std::bad_alloc();
    }
  } else if (json.status().code() == ErrorCode::kAllocation) {
    throw std::bad_alloc();
  }
  out += '?';
}

void AppendLocation(const Refusal& refusal, std::string_view source_name,
                    std::string& out) {
  if (refusal.line != 0) {
    out += " in text ";
    AppendJsonString(source_name, out);
    out += " line ";
    out += std::to_string(refusal.line);
    out += " column ";
    out += std::to_string(refusal.column);
  } else if (refusal.column != 0) {
    out += " in argument ";
    out += std::to_string(refusal.argument);
    out += " column ";
    out += std::to_string(refusal.column);
  }
}

}  // namespace

std::size_t FindInvalidUtf8(std::string_view text) noexcept {
  std::size_t i = 0;
  while (i < text.size()) {
    const std::size_t length = CharacterLength(text, i);
    if (length == 0) {
      return i;
    }
    i += length;
  }
  return text.size();
}

std::size_t CutUtf8(std::string_view text, std::size_t limit) noexcept {
  if (text.size() <= limit) {
    return text.size();
  }
  std::size_t cut = limit;
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) {
    --cut;
  }
  return cut;
}

bool IsKeySegment(std::string_view segment) noexcept {
  if (segment.empty() || segment.front() < 'a' || segment.front() > 'z') {
    return false;
  }
  return std::all_of(segment.begin(), segment.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || IsDigit(c) || c == '_';
  });
}

std::size_t FindKey(const SchemaData& schema, std::string_view key) noexcept {
  const auto it = std::lower_bound(
      schema.keys.begin(), schema.keys.end(), key,
      [](const KeySpec& spec, std::string_view k) { return spec.key < k; });
  if (it != schema.keys.end() && it->key == key) {
    return static_cast<std::size_t>(it - schema.keys.begin());
  }
  return schema.keys.size();
}

bool IsSection(const SchemaData& schema, std::string_view prefix) noexcept {
  // The keys starting with `prefix` are contiguous in byte order, from the
  // first key not below it.
  const auto it = std::lower_bound(
      schema.keys.begin(), schema.keys.end(), prefix,
      [](const KeySpec& spec, std::string_view k) { return spec.key < k; });
  for (auto i = it; i != schema.keys.end(); ++i) {
    const std::string_view key = i->key;
    if (!key.starts_with(prefix)) {
      return false;
    }
    if (key.size() > prefix.size() && key[prefix.size()] == '.') {
      return true;
    }
  }
  return false;
}

NumberScan ScanNumber(std::string_view text, std::size_t begin) noexcept {
  NumberScan scan;
  std::size_t i = begin;
  if (i < text.size() && text[i] == '-') {
    ++i;
  }
  if (i >= text.size() || !IsDigit(text[i])) {
    scan.end = i;
    return scan;
  }
  if (text[i] == '0') {
    ++i;
  } else {
    i = ScanDigits(text, i);
  }
  scan.kind = NumberKind::kInteger;
  if (i < text.size() && text[i] == '.') {
    const std::size_t end = ScanDigits(text, i + 1);
    if (end == std::string_view::npos) {
      scan.end = i + 1;
      return scan;
    }
    i = end;
    scan.kind = NumberKind::kDecimal;
  }
  if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
    ++i;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
      ++i;
    }
    const std::size_t end = ScanDigits(text, i);
    if (end == std::string_view::npos) {
      scan.end = i;
      return scan;
    }
    i = end;
    scan.kind = NumberKind::kDecimal;
  }
  scan.ok = true;
  scan.end = i;
  return scan;
}

ConfigRefusal ConvertNumber(std::string_view token, NumberKind kind,
                            ConfigType type, Value& value) noexcept {
  const char* first = token.data();
  const char* last = token.data() + token.size();
  if (type == ConfigType::kInteger) {
    if (kind != NumberKind::kInteger) {
      return ConfigRefusal::kWrongType;
    }
    std::int64_t integer = 0;
    const std::from_chars_result r = std::from_chars(first, last, integer);
    if (r.ec == std::errc::result_out_of_range) {
      return ConfigRefusal::kIntegerOverflow;
    }
    if (r.ec != std::errc() || r.ptr != last) {
      return ConfigRefusal::kWrongType;  // Not reached for a valid token.
    }
    value.integer = integer;
    return ConfigRefusal::kNone;
  }
  double number = 0.0;
  const std::from_chars_result r = std::from_chars(first, last, number);
  if (r.ec == std::errc::result_out_of_range) {
    return ConfigRefusal::kNumberRange;
  }
  if (r.ec != std::errc() || r.ptr != last || !std::isfinite(number)) {
    return ConfigRefusal::kNumberRange;  // Not reached for a valid token.
  }
  value.number = number;
  return ConfigRefusal::kNone;
}

ConfigRefusal CheckValue(const KeySpec& spec, const Value& value) noexcept {
  switch (spec.type) {
    case ConfigType::kBool:
      return ConfigRefusal::kNone;
    case ConfigType::kInteger:
      return value.integer < spec.integer_minimum ||
                     value.integer > spec.integer_maximum
                 ? ConfigRefusal::kOutOfBounds
                 : ConfigRefusal::kNone;
    case ConfigType::kNumber:
      // -0.0 and 0.0 compare equal: a bound of 0 admits both zeros.
      return value.number < spec.number_minimum ||
                     value.number > spec.number_maximum
                 ? ConfigRefusal::kOutOfBounds
                 : ConfigRefusal::kNone;
    case ConfigType::kString:
      return value.text.size() > spec.maximum_bytes
                 ? ConfigRefusal::kStringTooLong
                 : ConfigRefusal::kNone;
    case ConfigType::kChoice:
      return std::find(spec.choices.begin(), spec.choices.end(), value.text) ==
                     spec.choices.end()
                 ? ConfigRefusal::kNotAChoice
                 : ConfigRefusal::kNone;
  }
  return ConfigRefusal::kNone;
}

Status Refuse(const Refusal& refusal, std::string_view source_name,
              ConfigDiagnostic* diagnostic) noexcept {
  const std::string_view excerpt =
      refusal.key.substr(0, CutUtf8(refusal.key, kMaxConfigExcerptBytes));
  try {
    std::string message = "configuration refused: ";
    message += ConfigRefusalName(refusal.refusal);
    AppendLocation(refusal, source_name, message);
    if (!excerpt.empty()) {
      message += " key ";
      AppendJsonString(excerpt, message);
    }
    if (diagnostic != nullptr) {
      ConfigDiagnostic d;
      d.refusal = refusal.refusal;
      d.key = std::string(excerpt);
      d.line = refusal.line;
      d.column = refusal.column;
      d.argument = refusal.argument;
      *diagnostic = std::move(d);
    }
    return Status(ErrorCode::kConfiguration, message);
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

Status Commit(ConfigData& data, std::vector<Change>& changes,
              std::vector<ConfigNotice>& notices) noexcept {
  try {
    std::vector<Slot> slots = data.slots;
    std::vector<ConfigNotice> all = data.notices;
    all.reserve(all.size() + notices.size());
    for (Change& change : changes) {
      Slot& slot = slots[change.index];
      if (change.origin.source >= slot.origin.source) {
        slot.value = std::move(change.value);
        slot.origin = std::move(change.origin);
      }
    }
    for (ConfigNotice& notice : notices) {
      all.push_back(std::move(notice));
    }
    data.slots.swap(slots);
    data.notices.swap(all);
    return Status::Ok();
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

void AppendValueText(const KeySpec& spec, const Value& value,
                     std::string& out) {
  switch (spec.type) {
    case ConfigType::kBool:
      out += value.boolean ? "true" : "false";
      return;
    case ConfigType::kInteger:
      out += std::to_string(value.integer);
      return;
    case ConfigType::kNumber: {
      Result<Json> json = MakeJsonNumber(value.number);
      Result<std::string> written =
          json.ok() ? WriteJson(*json) : Result<std::string>(json.status());
      if (!written.ok()) {
        throw std::bad_alloc();  // Numbers are finite: only allocation.
      }
      out += *written;
      return;
    }
    case ConfigType::kString:
    case ConfigType::kChoice:
      AppendJsonString(value.text, out);
      return;
  }
}

Status AllocationFailure() noexcept { return Status(ErrorCode::kAllocation); }

}  // namespace imce::internal_foundation_io_config

namespace imce {

std::string_view ConfigRefusalName(ConfigRefusal refusal) noexcept {
  switch (refusal) {
    case ConfigRefusal::kNone:
      return "none";
    case ConfigRefusal::kTooLarge:
      return "too large";
    case ConfigRefusal::kInvalidUtf8:
      return "invalid UTF-8";
    case ConfigRefusal::kSyntax:
      return "syntax";
    case ConfigRefusal::kUnterminatedString:
      return "unterminated string";
    case ConfigRefusal::kInvalidEscape:
      return "invalid escape";
    case ConfigRefusal::kTrailingContent:
      return "trailing content";
    case ConfigRefusal::kUnsupportedValue:
      return "unsupported value";
    case ConfigRefusal::kKeyTooLong:
      return "key too long";
    case ConfigRefusal::kUnknownKey:
      return "unknown key";
    case ConfigRefusal::kDuplicateKey:
      return "duplicate key";
    case ConfigRefusal::kWrongType:
      return "wrong type";
    case ConfigRefusal::kIntegerOverflow:
      return "integer overflow";
    case ConfigRefusal::kNumberRange:
      return "number out of range";
    case ConfigRefusal::kOutOfBounds:
      return "out of bounds";
    case ConfigRefusal::kNotAChoice:
      return "not a choice";
    case ConfigRefusal::kStringTooLong:
      return "string too long";
    case ConfigRefusal::kMissingValue:
      return "missing value";
    case ConfigRefusal::kShortOption:
      return "short option";
    case ConfigRefusal::kUnexpectedValue:
      return "unexpected value";
  }
  return "unknown refusal";
}

}  // namespace imce
