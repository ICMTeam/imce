// SPDX-License-Identifier: Apache-2.0
// Reading configuration text and files (config.h): one pass over the text
// that checks the grammar and the schema together and stages the values;
// they are committed only when the whole text is accepted.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config_internal.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace internal_foundation_io_config {
namespace {

// A string token: where it ends (one past the closing quote) and the
// length of its decoded text, or the refusal and its offset.
struct StringScan {
  ConfigRefusal refusal = ConfigRefusal::kNone;
  std::size_t at = 0;  // offset of the refusal.
  std::size_t end = 0;
  std::size_t decoded_bytes = 0;
};

int HexValue(char c) noexcept {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// The code unit of "\uXXXX" at text[i] (the backslash), or -1.
std::int64_t ReadUnit(std::string_view text, std::size_t i) noexcept {
  if (text.size() - i < 6 || text[i] != '\\' || text[i + 1] != 'u') {
    return -1;
  }
  std::int64_t unit = 0;
  for (std::size_t k = i + 2; k < i + 6; ++k) {
    const int digit = HexValue(text[k]);
    if (digit < 0) {
      return -1;
    }
    unit = (unit * 16) + digit;
  }
  return unit;
}

// The code point of the escape at text[i] (the backslash) and its length
// in the text; code point -1 for an invalid escape.
struct Escape {
  std::int64_t code_point = -1;
  std::size_t length = 0;
};

Escape ReadEscape(std::string_view text, std::size_t i) noexcept {
  if (i + 1 >= text.size()) {
    return {};
  }
  constexpr std::string_view kSimple = "\"\\/bfnrt";
  constexpr std::string_view kDecoded = "\"\\/\b\f\n\r\t";
  const std::size_t simple = kSimple.find(text[i + 1]);
  if (simple != std::string_view::npos) {
    return {static_cast<unsigned char>(kDecoded[simple]), 2};
  }
  const std::int64_t unit = ReadUnit(text, i);
  if (unit < 0 || (unit >= 0xDC00 && unit <= 0xDFFF)) {
    return {};
  }
  if (unit < 0xD800 || unit > 0xDBFF) {
    return {unit, 6};
  }
  const std::int64_t low = ReadUnit(text, i + 6);
  if (low < 0xDC00 || low > 0xDFFF) {
    return {};
  }
  return {0x10000 + ((unit - 0xD800) << 10U) + (low - 0xDC00), 12};
}

std::size_t Utf8Length(std::int64_t code_point) noexcept {
  if (code_point < 0x80) {
    return 1;
  }
  if (code_point < 0x800) {
    return 2;
  }
  return code_point < 0x10000 ? 3 : 4;
}

void AppendUtf8(std::int64_t code_point, std::string& out) {
  const auto cp = static_cast<std::uint64_t>(code_point);
  const auto put = [&](std::uint64_t byte) {
    out += static_cast<char>(static_cast<unsigned char>(byte));
  };
  if (cp < 0x80U) {
    put(cp);
  } else if (cp < 0x800U) {
    put(0xC0U | (cp >> 6U));
    put(0x80U | (cp & 0x3FU));
  } else if (cp < 0x10000U) {
    put(0xE0U | (cp >> 12U));
    put(0x80U | ((cp >> 6U) & 0x3FU));
    put(0x80U | (cp & 0x3FU));
  } else {
    put(0xF0U | (cp >> 18U));
    put(0x80U | ((cp >> 12U) & 0x3FU));
    put(0x80U | ((cp >> 6U) & 0x3FU));
    put(0x80U | (cp & 0x3FU));
  }
}

// Scans the string whose opening quote is at text[begin]; the text is
// valid UTF-8. A line feed or carriage return before the closing quote,
// or the end of the text, leaves the string unterminated; another byte
// below 0x20 is a syntax error.
StringScan ScanString(std::string_view text, std::size_t begin) noexcept {
  StringScan scan;
  std::size_t i = begin + 1;
  while (true) {
    if (i >= text.size() || text[i] == '\n' || text[i] == '\r') {
      scan.refusal = ConfigRefusal::kUnterminatedString;
      scan.at = begin;
      return scan;
    }
    const char c = text[i];
    if (c == '"') {
      scan.end = i + 1;
      return scan;
    }
    if (static_cast<unsigned char>(c) < 0x20U) {
      scan.refusal = ConfigRefusal::kSyntax;
      scan.at = i;
      return scan;
    }
    if (c == '\\') {
      const Escape escape = ReadEscape(text, i);
      if (escape.code_point < 0) {
        scan.refusal = ConfigRefusal::kInvalidEscape;
        scan.at = i;
        return scan;
      }
      scan.decoded_bytes += Utf8Length(escape.code_point);
      i += escape.length;
    } else {
      ++scan.decoded_bytes;
      ++i;
    }
  }
}

// Decodes a scanned string (quotes excluded), stopping once at least
// `limit` bytes are written (possibly inside a character, which the
// excerpt of a diagnostic then cuts off); throws std::bad_alloc.
std::string DecodeString(std::string_view text, const StringScan& scan,
                         std::size_t begin,
                         std::size_t limit = kMaxConfigBytes) {
  std::string out;
  out.reserve(std::min(scan.decoded_bytes, limit + 4));
  std::size_t i = begin + 1;
  while (i + 1 < scan.end && out.size() < limit) {
    if (text[i] == '\\') {
      const Escape escape = ReadEscape(text, i);
      AppendUtf8(escape.code_point, out);
      i += escape.length;
    } else {
      out += text[i];
      ++i;
    }
  }
  return out;
}

class TextReader {
 public:
  TextReader(const SchemaData& schema, std::string_view text,
             std::string_view source_name)
      : schema_(schema),
        text_(text),
        source_name_(source_name),
        seen_(schema.keys.size(), false) {}

  // Reads the whole text; false with refusal() set when it is refused.
  // Throws std::bad_alloc.
  bool Read() {
    SkipSpace();
    if (!At('{')) {
      return Fail(ConfigRefusal::kSyntax, pos_);
    }
    if (!ReadObject(std::string())) {
      return false;
    }
    SkipSpace();
    if (pos_ < text_.size()) {
      return Fail(ConfigRefusal::kTrailingContent, pos_);
    }
    return true;
  }

  [[nodiscard]] const Refusal& refusal() const noexcept { return refusal_; }
  std::vector<Change>& changes() noexcept { return changes_; }
  std::vector<ConfigNotice>& notices() noexcept { return notices_; }

 private:
  [[nodiscard]] bool At(char c) const noexcept {
    return pos_ < text_.size() && text_[pos_] == c;
  }

  void SkipSpace() noexcept {
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (c == '\n') {
        ++line_;
        line_start_ = pos_ + 1;
      } else if (c != ' ' && c != '\t' && c != '\r') {
        return;
      }
      ++pos_;
    }
  }

  // The column of `offset`, on the current line.
  [[nodiscard]] std::size_t Column(std::size_t offset) const noexcept {
    return offset - line_start_ + 1;
  }

  bool Fail(ConfigRefusal refusal, std::size_t offset,
            std::string_view key = {}) noexcept {
    refusal_.refusal = refusal;
    refusal_.line = line_;
    refusal_.column = Column(offset);
    refusal_.key = key;
    return false;
  }

  // Reads the object whose '{' is at pos_; `prefix` is its section with a
  // trailing '.', or empty at the top.
  bool ReadObject(const std::string& prefix) {
    ++pos_;
    SkipSpace();
    if (At('}')) {
      ++pos_;
      return true;
    }
    while (true) {
      if (!ReadMember(prefix)) {
        return false;
      }
      SkipSpace();
      if (At('}')) {
        ++pos_;
        return true;
      }
      if (!At(',')) {
        return Fail(ConfigRefusal::kSyntax, pos_);
      }
      ++pos_;
      SkipSpace();
    }
  }

  bool ReadMember(const std::string& prefix) {
    if (!At('"')) {
      return Fail(ConfigRefusal::kSyntax, pos_);
    }
    const std::size_t key_at = pos_;
    const StringScan scan = ScanString(text_, pos_);
    if (scan.refusal != ConfigRefusal::kNone) {
      return Fail(scan.refusal, scan.at);
    }
    if (prefix.size() + scan.decoded_bytes > kMaxConfigKeyBytes) {
      // The whole key is too long; its excerpt is decoded only as far as
      // the diagnostic shows it.
      key_ = prefix +
             DecodeString(text_, scan, key_at, kMaxConfigExcerptBytes + 4);
      return Fail(ConfigRefusal::kKeyTooLong, key_at, key_);
    }
    std::string key = prefix + DecodeString(text_, scan, key_at);
    pos_ = scan.end;
    const std::string_view segment =
        std::string_view(key).substr(prefix.size());
    const std::size_t index = FindKey(schema_, key);
    const bool leaf = index < schema_.keys.size();
    const bool section =
        !leaf && IsKeySegment(segment) && IsSection(schema_, key);
    if (!IsKeySegment(segment) || (!leaf && !section)) {
      key_ = std::move(key);
      return Fail(ConfigRefusal::kUnknownKey, key_at, key_);
    }
    if (leaf ? seen_[index] : SeenSection(key)) {
      key_ = std::move(key);
      return Fail(ConfigRefusal::kDuplicateKey, key_at, key_);
    }
    const std::size_t key_line = line_;
    const std::size_t key_column = Column(key_at);
    SkipSpace();
    if (!At(':')) {
      return Fail(ConfigRefusal::kSyntax, pos_);
    }
    ++pos_;
    SkipSpace();
    if (leaf) {
      seen_[index] = true;
      return ReadValue(index, key_line, key_column);
    }
    sections_.push_back(key);
    if (!At('{')) {
      return FailNotObject();
    }
    key += '.';
    return ReadObject(key);
  }

  [[nodiscard]] bool SeenSection(const std::string& key) const noexcept {
    return std::find(sections_.begin(), sections_.end(), key) !=
           sections_.end();
  }

  // A section's value that is not an object.
  bool FailNotObject() {
    const std::size_t at = pos_;
    const ConfigRefusal kind = ScalarKind();
    if (kind != ConfigRefusal::kNone) {
      return Fail(kind, kind == ConfigRefusal::kSyntax ? pos_ : at);
    }
    return Fail(ConfigRefusal::kWrongType, at);
  }

  // Scans the scalar at pos_ without converting it: kNone for a string,
  // number, true or false (pos_ is then past it), otherwise the refusal
  // (kSyntax with pos_ at the failing byte, or kUnsupportedValue,
  // kUnterminatedString or kInvalidEscape).
  ConfigRefusal ScalarKind() {
    if (At('"')) {
      const StringScan scan = ScanString(text_, pos_);
      if (scan.refusal != ConfigRefusal::kNone) {
        pos_ = scan.at;
        return scan.refusal;
      }
      pos_ = scan.end;
      return ConfigRefusal::kNone;
    }
    if (At('[')) {
      return ConfigRefusal::kUnsupportedValue;
    }
    if (At('-') ||
        (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9')) {
      const NumberScan scan = ScanNumber(text_, pos_);
      pos_ = scan.end;
      return scan.ok ? ConfigRefusal::kNone : ConfigRefusal::kSyntax;
    }
    const std::string_view word = Word();
    if (word == "true" || word == "false") {
      pos_ += word.size();
      return ConfigRefusal::kNone;
    }
    return word == "null" ? ConfigRefusal::kUnsupportedValue
                          : ConfigRefusal::kSyntax;
  }

  // The run of ASCII letters at pos_.
  [[nodiscard]] std::string_view Word() const noexcept {
    std::size_t end = pos_;
    while (end < text_.size() && ((text_[end] >= 'a' && text_[end] <= 'z') ||
                                  (text_[end] >= 'A' && text_[end] <= 'Z'))) {
      ++end;
    }
    return text_.substr(pos_, end - pos_);
  }

  bool ReadValue(std::size_t index, std::size_t key_line,
                 std::size_t key_column);
  bool ReadTyped(const KeySpec& spec, std::size_t at, Value& value);

  const SchemaData& schema_;
  std::string_view text_;
  std::string_view source_name_;
  std::size_t pos_ = 0;
  std::size_t line_ = 1;
  std::size_t line_start_ = 0;
  std::vector<bool> seen_;
  std::vector<std::string> sections_;
  std::string key_;  // the key a refusal views.
  Refusal refusal_;
  std::vector<Change> changes_;
  std::vector<ConfigNotice> notices_;
};

bool TextReader::ReadValue(std::size_t index, std::size_t key_line,
                           std::size_t key_column) {
  const KeySpec& spec = schema_.keys[index];
  const std::size_t at = pos_;
  if (At('{')) {
    return Fail(ConfigRefusal::kWrongType, at, spec.key);
  }
  Value value;
  if (!ReadTyped(spec, at, value)) {
    return false;
  }
  const ConfigRefusal check = CheckValue(spec, value);
  if (check != ConfigRefusal::kNone) {
    return Fail(check, at, spec.key);
  }
  ConfigOrigin origin;
  origin.source = ConfigSource::kText;
  origin.name = std::string(source_name_);
  origin.line = key_line;
  origin.column = key_column;
  if (spec.deprecated) {
    notices_.push_back(ConfigNotice{spec.key, origin, spec.deprecation});
  }
  changes_.push_back(Change{index, std::move(value), std::move(origin)});
  return true;
}

// Reads the scalar at `at` (== pos_) as a value of the key's type.
bool TextReader::ReadTyped(const KeySpec& spec, std::size_t at, Value& value) {
  const bool is_string = At('"');
  const ConfigRefusal kind = ScalarKind();
  if (kind != ConfigRefusal::kNone) {
    return Fail(kind, kind == ConfigRefusal::kUnsupportedValue ? at : pos_,
                spec.key);
  }
  const std::string_view token = text_.substr(at, pos_ - at);
  switch (spec.type) {
    case ConfigType::kBool:
      if (token != "true" && token != "false") {
        return Fail(ConfigRefusal::kWrongType, at, spec.key);
      }
      value.boolean = token == "true";
      return true;
    case ConfigType::kInteger:
    case ConfigType::kNumber: {
      const NumberScan scan = ScanNumber(text_, at);
      if (is_string || !scan.ok || scan.end != pos_) {
        return Fail(ConfigRefusal::kWrongType, at, spec.key);
      }
      const ConfigRefusal r = ConvertNumber(token, scan.kind, spec.type, value);
      return r == ConfigRefusal::kNone || Fail(r, at, spec.key);
    }
    case ConfigType::kString:
    case ConfigType::kChoice: {
      if (!is_string) {
        return Fail(ConfigRefusal::kWrongType, at, spec.key);
      }
      const StringScan scan = ScanString(text_, at);
      const std::size_t limit = spec.type == ConfigType::kString
                                    ? spec.maximum_bytes
                                    : kMaxConfigTextBytes;
      if (scan.decoded_bytes > limit) {
        return Fail(spec.type == ConfigType::kString
                        ? ConfigRefusal::kStringTooLong
                        : ConfigRefusal::kNotAChoice,
                    at, spec.key);
      }
      value.text = DecodeString(text_, scan, at);
      return true;
    }
  }
  return true;
}

// The line and column of text[offset].
Refusal PositionOf(std::string_view text, std::size_t offset) noexcept {
  Refusal r;
  const std::string_view before = text.substr(0, offset);
  r.line = 1 + static_cast<std::size_t>(
                   std::count(before.begin(), before.end(), '\n'));
  const std::size_t newline = before.rfind('\n');
  r.column = offset - (newline == std::string_view::npos ? 0 : newline + 1) + 1;
  return r;
}

Status CheckSourceName(std::string_view name) noexcept {
  if (name.size() > kMaxConfigTextBytes ||
      FindInvalidUtf8(name) != name.size()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the source name is not UTF-8 of at most "
                  "kMaxConfigTextBytes bytes");
  }
  return Status::Ok();
}

Status ApplyChecked(ConfigData& data, std::string_view text,
                    std::string_view source_name,
                    ConfigDiagnostic* diagnostic) {
  if (text.size() > kMaxConfigBytes) {
    Refusal r;  // refers to the whole text: line 1, column 1.
    r.refusal = ConfigRefusal::kTooLarge;
    r.line = 1;
    r.column = 1;
    return Refuse(r, source_name, diagnostic);
  }
  const std::size_t invalid = FindInvalidUtf8(text);
  if (invalid != text.size()) {
    Refusal r = PositionOf(text, invalid);
    r.refusal = ConfigRefusal::kInvalidUtf8;
    return Refuse(r, source_name, diagnostic);
  }
  TextReader reader(data.schema, text, source_name);
  if (!reader.Read()) {
    return Refuse(reader.refusal(), source_name, diagnostic);
  }
  Status committed = Commit(data, reader.changes(), reader.notices());
  if (committed.ok() && diagnostic != nullptr) {
    *diagnostic = ConfigDiagnostic();
  }
  return committed;
}

}  // namespace
}  // namespace internal_foundation_io_config

Status ApplyConfigText(Config& config, std::string_view text,
                       std::string_view source_name,
                       ConfigDiagnostic* diagnostic) noexcept {
  using internal_foundation_io_config::Access;
  if (Status s = internal_foundation_io_config::CheckSourceName(source_name);
      !s.ok()) {
    return s;
  }
  try {
    return internal_foundation_io_config::ApplyChecked(
        *Access::Data(config), text, source_name, diagnostic);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_config::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_config::AllocationFailure();
  }
}

Status ApplyConfigFile(Config& config, const std::filesystem::path& path,
                       ConfigDiagnostic* diagnostic) noexcept {
  const std::string_view name = path.native();
  if (Status s = internal_foundation_io_config::CheckSourceName(name);
      !s.ok()) {
    return s;
  }
  if (name.find('\0') != std::string_view::npos) {
    return Status(ErrorCode::kInvalidArgument, "the path holds a NUL");
  }
  Result<std::string> text = ReadTextFile(path, kMaxConfigBytes);
  if (!text.ok()) {
    if (text.status().code() == ErrorCode::kOverflow) {
      internal_foundation_io_config::Refusal r;
      r.refusal = ConfigRefusal::kTooLarge;
      r.line = 1;
      r.column = 1;
      return internal_foundation_io_config::Refuse(r, name, diagnostic);
    }
    return text.status();
  }
  return ApplyConfigText(config, *text, name, diagnostic);
}

}  // namespace imce
