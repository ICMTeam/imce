// SPDX-License-Identifier: Apache-2.0
// Exact JSON values of contract documents: a strict reader that keeps each
// number's text and its exact decimal value (sign, significant digits and
// exponent), the canonical writer and JSON equality.
#include "imce/foundation/records/value.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "value_internal.h"

namespace imce {
namespace internal_foundation_records_value {

/// One member of an object.
struct RecordMember {
  std::string key;
  RecordValue value;
};

/// The parts of a RecordValue that are not held inline.
struct RecordStorage {
  // The string, or the text of a number.
  std::string text;
  // A number is (negative ? -1 : 1) * digits * 10^exponent, with digits
  // the significant decimal digits without leading or trailing zeros
  // (empty for zero).
  bool negative = false;
  std::string digits;
  std::int64_t exponent = 0;
  std::vector<RecordValue> items;
  std::vector<RecordMember> members;
};

void RecordStorageDeleter::operator()(RecordStorage* storage) const noexcept {
  // The deleter of the unique_ptr that owns the storage.
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
  delete storage;
}

/// Access to the private parts of RecordValue for this file.
struct RecordAccess {
  static RecordStorage* Storage(const RecordValue& value) noexcept {
    return value.storage_.get();
  }
  static std::uint16_t Height(const RecordValue& value) noexcept {
    return value.height_;
  }
  static Result<RecordValue> Make(RecordKind kind) noexcept {
    RecordValue value;
    // nothrow new: a failed allocation is a status, not an exception; the
    // unique_ptr of the value owns the storage at once.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto* storage = new (std::nothrow) RecordStorage();
    if (storage == nullptr) {
      return Status(ErrorCode::kAllocation,
                    "the record value cannot be allocated");
    }
    value.storage_.reset(storage);
    value.kind_ = kind;
    value.height_ =
        kind == RecordKind::kArray || kind == RecordKind::kObject ? 1 : 0;
    return value;
  }
  static void SetHeight(RecordValue& value, std::uint16_t height) noexcept {
    value.height_ = height;
  }
};

namespace {

Status NoMemory() {
  return Status(ErrorCode::kAllocation, "the record value cannot be allocated");
}

bool IsDigit(char c) { return c >= '0' && c <= '9'; }

// Decodes one UTF-8 sequence at `text[*index]`; returns false for a
// sequence that is not valid UTF-8 (overlong, surrogate, above U+10FFFF or
// truncated).
bool DecodeUtf8(std::string_view text, std::size_t* index,
                std::uint32_t* code_point) {
  const auto byte = [&](std::size_t i) {
    return static_cast<std::uint8_t>(text[i]);
  };
  const std::size_t start = *index;
  const std::uint8_t lead = byte(start);
  std::size_t length = 0;
  std::uint32_t value = 0;
  std::uint32_t minimum = 0;
  if (lead < 0x80U) {
    *code_point = lead;
    *index = start + 1;
    return true;
  }
  if (lead >= 0xC2U && lead <= 0xDFU) {
    length = 2;
    value = lead & 0x1FU;
    minimum = 0x80U;
  } else if (lead >= 0xE0U && lead <= 0xEFU) {
    length = 3;
    value = lead & 0x0FU;
    minimum = 0x800U;
  } else if (lead >= 0xF0U && lead <= 0xF4U) {
    length = 4;
    value = lead & 0x07U;
    minimum = 0x10000U;
  } else {
    return false;
  }
  if (text.size() - start < length) {
    return false;
  }
  for (std::size_t i = 1; i < length; ++i) {
    const std::uint8_t next = byte(start + i);
    if ((next & 0xC0U) != 0x80U) {
      return false;
    }
    value = (value << 6U) | (next & 0x3FU);
  }
  if (value < minimum || value > 0x10FFFFU ||
      (value >= 0xD800U && value <= 0xDFFFU)) {
    return false;
  }
  *code_point = value;
  *index = start + length;
  return true;
}

// The byte offset of the first sequence of `text` that is not valid UTF-8,
// or npos.
std::size_t InvalidUtf8Offset(std::string_view text) {
  std::size_t index = 0;
  std::uint32_t code_point = 0;
  while (index < text.size()) {
    if (!DecodeUtf8(text, &index, &code_point)) {
      return index;
    }
  }
  return std::string_view::npos;
}

bool IsValidUtf8(std::string_view text) {
  return InvalidUtf8Offset(text) == std::string_view::npos;
}

void AppendUtf8(std::uint32_t code_point, std::string& out) {
  if (code_point < 0x80U) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800U) {
    out.push_back(static_cast<char>(0xC0U | (code_point >> 6U)));
    out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
  } else if (code_point < 0x10000U) {
    out.push_back(static_cast<char>(0xE0U | (code_point >> 12U)));
    out.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
  } else {
    out.push_back(static_cast<char>(0xF0U | (code_point >> 18U)));
    out.push_back(static_cast<char>(0x80U | ((code_point >> 12U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
  }
}

// The length of the JSON number token at the start of `text` (RFC 8259
// grammar), or 0 if there is none.
std::size_t NumberTokenLength(std::string_view text) {
  std::size_t i = 0;
  if (i < text.size() && text[i] == '-') {
    ++i;
  }
  if (i >= text.size() || !IsDigit(text[i])) {
    return 0;
  }
  if (text[i] == '0') {
    ++i;
  } else {
    while (i < text.size() && IsDigit(text[i])) {
      ++i;
    }
  }
  if (i < text.size() && text[i] == '.') {
    ++i;
    if (i >= text.size() || !IsDigit(text[i])) {
      return 0;
    }
    while (i < text.size() && IsDigit(text[i])) {
      ++i;
    }
  }
  if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
    ++i;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
      ++i;
    }
    if (i >= text.size() || !IsDigit(text[i])) {
      return 0;
    }
    while (i < text.size() && IsDigit(text[i])) {
      ++i;
    }
  }
  return i;
}

// Fills the exact decimal parts of a number from its token, which has
// NumberTokenLength() == token.size(). Returns kEncoding beyond the limits
// of ADR 0005.
Status SetNumberParts(std::string_view token, RecordStorage& storage) {
  if (token.size() > kMaxRecordNumberLength) {
    return Status(ErrorCode::kEncoding,
                  "a number has more than 100 characters");
  }
  std::size_t i = 0;
  storage.negative = token[0] == '-';
  if (storage.negative) {
    ++i;
  }
  std::string digits;
  std::int64_t fraction_digits = 0;
  for (; i < token.size() && IsDigit(token[i]); ++i) {
    digits.push_back(token[i]);
  }
  if (i < token.size() && token[i] == '.') {
    for (++i; i < token.size() && IsDigit(token[i]); ++i) {
      digits.push_back(token[i]);
      ++fraction_digits;
    }
  }
  std::int64_t exponent = 0;
  if (i < token.size()) {  // 'e' or 'E'
    ++i;
    bool negative = false;
    if (token[i] == '+' || token[i] == '-') {
      negative = token[i] == '-';
      ++i;
    }
    // At most 100 characters: the value fits, but the limit is checked on
    // the value, so leading zeros do not count.
    for (; i < token.size(); ++i) {
      exponent = (exponent * 10) + (token[i] - '0');
      if (exponent > kMaxRecordExponent) {
        return Status(ErrorCode::kEncoding,
                      "a number exponent is beyond +-9999");
      }
    }
    if (negative) {
      exponent = -exponent;
    }
  }
  const std::size_t first = digits.find_first_not_of('0');
  if (first == std::string::npos) {
    storage.digits.clear();
    storage.exponent = 0;
    return Status::Ok();
  }
  const std::size_t last = digits.find_last_not_of('0');
  storage.digits = digits.substr(first, last - first + 1);
  storage.exponent = exponent - fraction_digits +
                     static_cast<std::int64_t>(digits.size() - 1 - last);
  return Status::Ok();
}

int Sign(const RecordStorage& number) {
  if (number.digits.empty()) {
    return 0;
  }
  return number.negative ? -1 : 1;
}

// Compares |a| and |b| of two nonzero numbers.
int CompareMagnitude(const RecordStorage& a, const RecordStorage& b) {
  const std::int64_t a_top =
      static_cast<std::int64_t>(a.digits.size()) + a.exponent;
  const std::int64_t b_top =
      static_cast<std::int64_t>(b.digits.size()) + b.exponent;
  if (a_top != b_top) {
    return a_top < b_top ? -1 : 1;
  }
  const int order = a.digits.compare(b.digits);
  if (order == 0) {
    return 0;
  }
  return order < 0 ? -1 : 1;
}

}  // namespace

// Declared in value_internal.h.
int CompareNumbers(const RecordValue& a, const RecordValue& b) noexcept {
  const RecordStorage& x = *RecordAccess::Storage(a);
  const RecordStorage& y = *RecordAccess::Storage(b);
  const int x_sign = Sign(x);
  const int y_sign = Sign(y);
  if (x_sign != y_sign) {
    return x_sign < y_sign ? -1 : 1;
  }
  if (x_sign == 0) {
    return 0;
  }
  const int magnitude = CompareMagnitude(x, y);
  return x_sign > 0 ? magnitude : -magnitude;
}

bool IsUtf8(std::string_view text) noexcept { return IsValidUtf8(text); }

std::size_t CodePointCount(std::string_view utf8) noexcept {
  std::size_t count = 0;
  for (const char c : utf8) {
    if ((static_cast<std::uint8_t>(c) & 0xC0U) != 0x80U) {
      ++count;
    }
  }
  return count;
}

namespace {

/// The strict reader (see the file description of value.h).
class Reader {
 public:
  explicit Reader(std::string_view text) : text_(text) {}

  Result<RecordValue> Read() {
    const std::size_t invalid = InvalidUtf8Offset(text_);
    if (invalid != std::string_view::npos) {
      index_ = invalid;
      return Fail("the text is not valid UTF-8");
    }
    if (text_.starts_with("\xEF\xBB\xBF")) {
      return Fail("a byte order mark is not JSON");
    }
    SkipSpace();
    Result<RecordValue> value = Value(0);
    if (!value.ok()) {
      return value.status();
    }
    SkipSpace();
    if (index_ != text_.size()) {
      return Fail("extra text after the value");
    }
    return value;
  }

 private:
  Status Fail(std::string_view reason) const {
    std::string message(reason);
    message += " at byte ";
    message += std::to_string(index_);
    return Status(ErrorCode::kEncoding, message);
  }

  void SkipSpace() {
    while (index_ < text_.size()) {
      const char c = text_[index_];
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
        return;
      }
      ++index_;
    }
  }

  bool Literal(std::string_view word) {
    if (text_.substr(index_).starts_with(word)) {
      index_ += word.size();
      return true;
    }
    return false;
  }

  Result<RecordValue> Value(int depth) {
    if (index_ >= text_.size()) {
      return Fail("a value is missing");
    }
    const char c = text_[index_];
    if (c == '{' || c == '[') {
      if (depth >= kMaxRecordDepth) {
        return Fail("values nest deeper than 256");
      }
      return c == '{' ? Object(depth + 1) : Array(depth + 1);
    }
    if (c == '"') {
      Result<RecordValue> value = RecordAccess::Make(RecordKind::kString);
      if (!value.ok()) {
        return value.status();
      }
      const Status status = String(RecordAccess::Storage(*value)->text);
      if (!status.ok()) {
        return status;
      }
      return value;
    }
    if (Literal("true")) {
      return RecordValue::Bool(true);
    }
    if (Literal("false")) {
      return RecordValue::Bool(false);
    }
    if (Literal("null")) {
      return RecordValue::Null();
    }
    const std::size_t length = NumberTokenLength(text_.substr(index_));
    if (length == 0) {
      return Fail("not a JSON value");
    }
    Result<RecordValue> value = MakeRecordNumber(text_.substr(index_, length));
    if (!value.ok()) {
      return value.status().code() == ErrorCode::kEncoding
                 ? Fail(value.status().message())
                 : value.status();
    }
    index_ += length;
    return value;
  }

  // Reads four hexadecimal digits after "\u".
  bool Hex(std::uint32_t* value) {
    if (text_.size() - index_ < 4) {
      return false;
    }
    std::uint32_t result = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = text_[index_++];
      std::uint32_t digit = 0;
      if (c >= '0' && c <= '9') {
        digit = static_cast<std::uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        digit = static_cast<std::uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        digit = static_cast<std::uint32_t>(c - 'A' + 10);
      } else {
        return false;
      }
      result = (result << 4U) | digit;
    }
    *value = result;
    return true;
  }

  Status String(std::string& out) {
    ++index_;  // the opening quotation mark
    while (true) {
      if (index_ >= text_.size()) {
        return Fail("a string is not closed");
      }
      const char c = text_[index_];
      if (c == '"') {
        ++index_;
        return Status::Ok();
      }
      if (static_cast<std::uint8_t>(c) < 0x20U) {
        return Fail("a control character in a string");
      }
      if (c != '\\') {
        out.push_back(c);
        ++index_;
        continue;
      }
      ++index_;
      if (index_ >= text_.size()) {
        return Fail("a string is not closed");
      }
      const char escape = text_[index_++];
      switch (escape) {
        case '"':
        case '\\':
        case '/':
          out.push_back(escape);
          break;
        case 'b':
          out.push_back('\b');
          break;
        case 'f':
          out.push_back('\f');
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'u': {
          std::uint32_t unit = 0;
          if (!Hex(&unit)) {
            return Fail("a malformed \\u escape");
          }
          if (unit >= 0xDC00U && unit <= 0xDFFFU) {
            return Fail("an unpaired surrogate escape");
          }
          if (unit >= 0xD800U && unit <= 0xDBFFU) {
            std::uint32_t low = 0;
            if (!text_.substr(index_).starts_with("\\u")) {
              return Fail("an unpaired surrogate escape");
            }
            index_ += 2;
            if (!Hex(&low)) {
              return Fail("a malformed \\u escape");
            }
            if (low < 0xDC00U || low > 0xDFFFU) {
              return Fail("an unpaired surrogate escape");
            }
            unit = 0x10000U + ((unit - 0xD800U) << 10U) + (low - 0xDC00U);
          }
          AppendUtf8(unit, out);
          break;
        }
        default:
          return Fail("an invalid escape in a string");
      }
    }
  }

  Result<RecordValue> Array(int depth) {
    Result<RecordValue> array = RecordAccess::Make(RecordKind::kArray);
    if (!array.ok()) {
      return array.status();
    }
    ++index_;
    SkipSpace();
    if (index_ < text_.size() && text_[index_] == ']') {
      ++index_;
      return array;
    }
    while (true) {
      SkipSpace();
      Result<RecordValue> item = Value(depth);
      if (!item.ok()) {
        return item.status();
      }
      const Status status = array->Append(std::move(*item));
      if (!status.ok()) {
        return status;
      }
      SkipSpace();
      if (index_ < text_.size() && text_[index_] == ',') {
        ++index_;
        continue;
      }
      if (index_ < text_.size() && text_[index_] == ']') {
        ++index_;
        return array;
      }
      return Fail("expected ',' or ']' in an array");
    }
  }

  Result<RecordValue> Object(int depth) {
    Result<RecordValue> object = RecordAccess::Make(RecordKind::kObject);
    if (!object.ok()) {
      return object.status();
    }
    ++index_;
    SkipSpace();
    if (index_ < text_.size() && text_[index_] == '}') {
      ++index_;
      return object;
    }
    std::set<std::string, std::less<>> keys;
    RecordStorage& storage = *RecordAccess::Storage(*object);
    while (true) {
      SkipSpace();
      if (index_ >= text_.size() || text_[index_] != '"') {
        return Fail("expected a key in an object");
      }
      std::string key;
      const Status status = String(key);
      if (!status.ok()) {
        return status;
      }
      if (!keys.insert(key).second) {
        return Fail("an object repeats a key");
      }
      SkipSpace();
      if (index_ >= text_.size() || text_[index_] != ':') {
        return Fail("expected ':' in an object");
      }
      ++index_;
      SkipSpace();
      Result<RecordValue> value = Value(depth);
      if (!value.ok()) {
        return value.status();
      }
      const auto height = static_cast<std::uint16_t>(std::max<int>(
          RecordAccess::Height(*object), RecordAccess::Height(*value) + 1));
      storage.members.push_back(
          RecordMember{std::move(key), std::move(*value)});
      RecordAccess::SetHeight(*object, height);
      SkipSpace();
      if (index_ < text_.size() && text_[index_] == ',') {
        ++index_;
        continue;
      }
      if (index_ < text_.size() && text_[index_] == '}') {
        ++index_;
        return object;
      }
      return Fail("expected ',' or '}' in an object");
    }
  }

  std::string_view text_;
  std::size_t index_ = 0;
};

void WriteString(std::string_view text, std::string& out) {
  constexpr std::string_view kHex = "0123456789abcdef";
  out.push_back('"');
  for (const char c : text) {
    const auto byte = static_cast<std::uint8_t>(c);
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (byte < 0x20U) {
          out += "\\u00";
          out.push_back(kHex[byte >> 4U]);
          out.push_back(kHex[byte & 0x0FU]);
        } else {
          out.push_back(c);
        }
    }
  }
  out.push_back('"');
}

// Height-bounded recursion (at most kMaxRecordDepth levels).
void Write(const RecordValue& value, std::string& out) {
  const RecordStorage* storage = RecordAccess::Storage(value);
  switch (value.kind()) {
    case RecordKind::kNull:
      out += "null";
      return;
    case RecordKind::kBoolean:
      out += *value.AsBool() ? "true" : "false";
      return;
    case RecordKind::kNumber:
      out += storage->text;
      return;
    case RecordKind::kString:
      WriteString(storage->text, out);
      return;
    case RecordKind::kArray: {
      out.push_back('[');
      bool first = true;
      for (const RecordValue& item : storage->items) {
        if (!first) {
          out.push_back(',');
        }
        first = false;
        Write(item, out);
      }
      out.push_back(']');
      return;
    }
    case RecordKind::kObject: {
      std::vector<const RecordMember*> order;
      order.reserve(storage->members.size());
      for (const RecordMember& member : storage->members) {
        order.push_back(&member);
      }
      std::sort(order.begin(), order.end(),
                [](const RecordMember* a, const RecordMember* b) {
                  return a->key < b->key;
                });
      out.push_back('{');
      bool first = true;
      for (const RecordMember* member : order) {
        if (!first) {
          out.push_back(',');
        }
        first = false;
        WriteString(member->key, out);
        out.push_back(':');
        Write(member->value, out);
      }
      out.push_back('}');
      return;
    }
  }
}

// Height-bounded recursion.
Result<RecordValue> Clone(const RecordValue& value) {
  if (value.kind() == RecordKind::kNull) {
    return RecordValue::Null();
  }
  if (value.kind() == RecordKind::kBoolean) {
    return RecordValue::Bool(*value.AsBool());
  }
  Result<RecordValue> copy = RecordAccess::Make(value.kind());
  if (!copy.ok()) {
    return copy.status();
  }
  const RecordStorage& from = *RecordAccess::Storage(value);
  RecordStorage& to = *RecordAccess::Storage(*copy);
  to.text = from.text;
  to.negative = from.negative;
  to.digits = from.digits;
  to.exponent = from.exponent;
  to.items.reserve(from.items.size());
  for (const RecordValue& item : from.items) {
    Result<RecordValue> element = Clone(item);
    if (!element.ok()) {
      return element.status();
    }
    to.items.push_back(std::move(*element));
  }
  to.members.reserve(from.members.size());
  for (const RecordMember& member : from.members) {
    Result<RecordValue> element = Clone(member.value);
    if (!element.ok()) {
      return element.status();
    }
    to.members.push_back(RecordMember{member.key, std::move(*element)});
  }
  RecordAccess::SetHeight(*copy, RecordAccess::Height(value));
  return copy;
}

}  // namespace
}  // namespace internal_foundation_records_value

using internal_foundation_records_value::RecordAccess;
using internal_foundation_records_value::RecordMember;
using internal_foundation_records_value::RecordStorage;

RecordValue::RecordValue() noexcept = default;

RecordValue::RecordValue(RecordValue&& other) noexcept
    : kind_(other.kind_),
      boolean_(other.boolean_),
      height_(other.height_),
      storage_(std::move(other.storage_)) {
  other.kind_ = RecordKind::kNull;
  other.boolean_ = false;
  other.height_ = 0;
}

RecordValue& RecordValue::operator=(RecordValue&& other) noexcept {
  if (this != &other) {
    kind_ = other.kind_;
    boolean_ = other.boolean_;
    height_ = other.height_;
    storage_ = std::move(other.storage_);
    other.kind_ = RecordKind::kNull;
    other.boolean_ = false;
    other.height_ = 0;
  }
  return *this;
}

RecordValue::~RecordValue() = default;

RecordValue RecordValue::Bool(bool value) noexcept {
  RecordValue result;
  result.kind_ = RecordKind::kBoolean;
  result.boolean_ = value;
  return result;
}

Result<bool> RecordValue::AsBool() const noexcept {
  if (kind_ != RecordKind::kBoolean) {
    return Status(ErrorCode::kInvalidState, "the value is not a boolean");
  }
  return boolean_;
}

Result<std::string_view> RecordValue::AsNumberText() const noexcept {
  if (kind_ != RecordKind::kNumber) {
    return Status(ErrorCode::kInvalidState, "the value is not a number");
  }
  return std::string_view(storage_->text);
}

Result<bool> RecordValue::IsInteger() const noexcept {
  if (kind_ != RecordKind::kNumber) {
    return Status(ErrorCode::kInvalidState, "the value is not a number");
  }
  return storage_->digits.empty() || storage_->exponent >= 0;
}

Result<double> RecordValue::AsDouble() const noexcept {
  if (kind_ != RecordKind::kNumber) {
    return Status(ErrorCode::kInvalidState, "the value is not a number");
  }
  if (storage_->digits.empty()) {
    return storage_->negative ? -0.0 : 0.0;
  }
  const std::string& text = storage_->text;
  double value = 0.0;
  const std::from_chars_result parsed =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (parsed.ec != std::errc() || value == 0.0 || !std::isfinite(value)) {
    return Status(ErrorCode::kOverflow,
                  "the number is outside the range of double");
  }
  return value;
}

namespace {

// The magnitude of an integral number, or kOverflow above `limit`.
Result<std::uint64_t> Magnitude(const RecordStorage& number,
                                std::uint64_t limit) {
  std::uint64_t value = 0;
  const auto push = [&](std::uint64_t digit) {
    if (value > (limit - digit) / 10U) {
      return false;
    }
    value = (value * 10U) + digit;
    return true;
  };
  for (const char c : number.digits) {
    if (!push(static_cast<std::uint64_t>(c - '0'))) {
      return Status(ErrorCode::kOverflow, "the integer does not fit");
    }
  }
  for (std::int64_t i = 0; i < number.exponent; ++i) {
    if (!push(0)) {
      return Status(ErrorCode::kOverflow, "the integer does not fit");
    }
  }
  return value;
}

}  // namespace

Result<std::int64_t> RecordValue::AsInt64() const noexcept {
  const Result<bool> integer = IsInteger();
  if (!integer.ok()) {
    return integer.status();
  }
  if (!*integer) {
    return Status(ErrorCode::kInvalidArgument, "the number is not an integer");
  }
  constexpr std::uint64_t kLargest =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  const Result<std::uint64_t> magnitude =
      Magnitude(*storage_, storage_->negative ? kLargest + 1U : kLargest);
  if (!magnitude.ok()) {
    return magnitude.status();
  }
  if (!storage_->negative) {
    return static_cast<std::int64_t>(*magnitude);
  }
  if (*magnitude == kLargest + 1U) {
    return std::numeric_limits<std::int64_t>::min();
  }
  return -static_cast<std::int64_t>(*magnitude);
}

Result<std::uint64_t> RecordValue::AsUint64() const noexcept {
  const Result<bool> integer = IsInteger();
  if (!integer.ok()) {
    return integer.status();
  }
  if (!*integer) {
    return Status(ErrorCode::kInvalidArgument, "the number is not an integer");
  }
  if (storage_->negative && !storage_->digits.empty()) {
    return Status(ErrorCode::kOverflow, "the integer is negative");
  }
  return Magnitude(*storage_, std::numeric_limits<std::uint64_t>::max());
}

Result<std::string_view> RecordValue::AsString() const noexcept {
  if (kind_ != RecordKind::kString) {
    return Status(ErrorCode::kInvalidState, "the value is not a string");
  }
  return std::string_view(storage_->text);
}

std::size_t RecordValue::size() const noexcept {
  if (kind_ == RecordKind::kArray) {
    return storage_->items.size();
  }
  if (kind_ == RecordKind::kObject) {
    return storage_->members.size();
  }
  return 0;
}

Result<const RecordValue*> RecordValue::At(std::size_t index) const noexcept {
  if (kind_ != RecordKind::kArray && kind_ != RecordKind::kObject) {
    return Status(ErrorCode::kInvalidState,
                  "the value is not an array or an object");
  }
  if (index >= size()) {
    return Status(ErrorCode::kIndex, "the index is out of range");
  }
  return kind_ == RecordKind::kArray ? &storage_->items[index]
                                     : &storage_->members[index].value;
}

Result<std::string_view> RecordValue::KeyAt(std::size_t index) const noexcept {
  if (kind_ != RecordKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  if (index >= storage_->members.size()) {
    return Status(ErrorCode::kIndex, "the index is out of range");
  }
  return std::string_view(storage_->members[index].key);
}

Result<const RecordValue*> RecordValue::Find(
    std::string_view key) const noexcept {
  if (kind_ != RecordKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  for (const RecordMember& member : storage_->members) {
    if (member.key == key) {
      return &member.value;
    }
  }
  return Status(ErrorCode::kIndex, "the object has no such member");
}

Status RecordValue::Append(RecordValue&& value) noexcept {
  if (kind_ != RecordKind::kArray) {
    return Status(ErrorCode::kInvalidState, "the value is not an array");
  }
  if (&value == this) {
    return Status(ErrorCode::kInvalidArgument, "an array cannot hold itself");
  }
  if (value.height_ >= kMaxRecordDepth) {
    return Status(ErrorCode::kInvalidArgument,
                  "values would nest deeper than 256");
  }
  const auto height = static_cast<std::uint16_t>(value.height_ + 1);
  try {
    storage_->items.push_back(std::move(value));
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
  height_ = std::max(height_, height);
  return Status::Ok();
}

Status RecordValue::Set(std::string_view key, RecordValue&& value) noexcept {
  if (kind_ != RecordKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  if (&value == this) {
    return Status(ErrorCode::kInvalidArgument, "an object cannot hold itself");
  }
  if (value.height_ >= kMaxRecordDepth) {
    return Status(ErrorCode::kInvalidArgument,
                  "values would nest deeper than 256");
  }
  if (!internal_foundation_records_value::IsValidUtf8(key)) {
    return Status(ErrorCode::kEncoding, "the key is not valid UTF-8");
  }
  const auto height = static_cast<std::uint16_t>(value.height_ + 1);
  std::vector<RecordMember>& members = storage_->members;
  for (RecordMember& member : members) {
    if (member.key == key) {
      member.value = std::move(value);
      std::uint16_t largest = 1;
      for (const RecordMember& other : members) {
        largest = std::max(largest,
                           static_cast<std::uint16_t>(other.value.height_ + 1));
      }
      height_ = largest;
      return Status::Ok();
    }
  }
  try {
    // The key may view a key of this object: copy it before the vector
    // grows.
    std::string copy(key);
    members.push_back(RecordMember{std::move(copy), RecordValue()});
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
  members.back().value = std::move(value);
  height_ = std::max(height_, height);
  return Status::Ok();
}

bool RecordValue::Equals(const RecordValue& other) const noexcept {
  if (kind_ != other.kind_) {
    return false;
  }
  switch (kind_) {
    case RecordKind::kNull:
      return true;
    case RecordKind::kBoolean:
      return boolean_ == other.boolean_;
    case RecordKind::kNumber:
      return internal_foundation_records_value::CompareNumbers(*this, other) ==
             0;
    case RecordKind::kString:
      return storage_->text == other.storage_->text;
    case RecordKind::kArray: {
      const std::vector<RecordValue>& a = storage_->items;
      const std::vector<RecordValue>& b = other.storage_->items;
      if (a.size() != b.size()) {
        return false;
      }
      for (std::size_t i = 0; i < a.size(); ++i) {
        if (!a[i].Equals(b[i])) {
          return false;
        }
      }
      return true;
    }
    case RecordKind::kObject: {
      if (size() != other.size()) {
        return false;
      }
      // Keys are unique, so equal sizes and every key of this object
      // found with an equal value in the other mean the same key set.
      return std::ranges::all_of(
          storage_->members, [&other](const RecordMember& member) {
            const Result<const RecordValue*> found = other.Find(member.key);
            return found.ok() && member.value.Equals(**found);
          });
    }
  }
  return false;
}

Result<RecordValue> MakeRecordNumber(std::string_view text) noexcept {
  try {
    if (text.empty() || internal_foundation_records_value::NumberTokenLength(
                            text) != text.size()) {
      return Status(ErrorCode::kEncoding, "not a JSON number");
    }
    Result<RecordValue> value = RecordAccess::Make(RecordKind::kNumber);
    if (!value.ok()) {
      return value.status();
    }
    RecordStorage& storage = *RecordAccess::Storage(*value);
    const Status status =
        internal_foundation_records_value::SetNumberParts(text, storage);
    if (!status.ok()) {
      return status;
    }
    storage.text = text;
    return value;
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
}

Result<RecordValue> MakeRecordString(std::string_view text) noexcept {
  if (!internal_foundation_records_value::IsValidUtf8(text)) {
    return Status(ErrorCode::kEncoding, "the string is not valid UTF-8");
  }
  Result<RecordValue> value = RecordAccess::Make(RecordKind::kString);
  if (!value.ok()) {
    return value.status();
  }
  try {
    RecordAccess::Storage(*value)->text = text;
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
  return value;
}

Result<RecordValue> MakeRecordArray() noexcept {
  return RecordAccess::Make(RecordKind::kArray);
}

Result<RecordValue> MakeRecordObject() noexcept {
  return RecordAccess::Make(RecordKind::kObject);
}

Result<RecordValue> CloneRecordValue(const RecordValue& value) noexcept {
  try {
    return internal_foundation_records_value::Clone(value);
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
}

Result<RecordValue> ReadRecordText(std::string_view text) noexcept {
  try {
    internal_foundation_records_value::Reader reader(text);
    return reader.Read();
  } catch (const std::exception&) {
    return internal_foundation_records_value::NoMemory();
  }
}

Result<std::string> WriteRecordText(const RecordValue& value) noexcept {
  try {
    std::string out;
    internal_foundation_records_value::Write(value, out);
    return out;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the text cannot be allocated");
  }
}

Result<RecordValue> RecordValueFromJson(const Json& value) noexcept {
  const Result<std::string> text = WriteJson(value);
  if (!text.ok()) {
    return text.status();
  }
  Result<RecordValue> result = ReadRecordText(*text);
  if (!result.ok() && result.status().code() == ErrorCode::kEncoding) {
    // WriteJson() writes only text this reader accepts.
    return Status(ErrorCode::kInternal, result.status().message());
  }
  return result;
}

Result<Json> RecordValueToJson(const RecordValue& value) noexcept {
  const Result<std::string> text = WriteRecordText(value);
  if (!text.ok()) {
    return text.status();
  }
  return ParseJson(*text);
}

}  // namespace imce
