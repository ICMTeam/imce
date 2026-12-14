// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/json.h"

// POSIX newlocale and uselocale are declared only by <locale.h>.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <locale.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace internal_foundation_io_json {

/// A member of an object.
struct Member {
  std::string key;
  Json value;
};

/// The storage of a string, an array or an object.
struct JsonStorage {
  std::string text;
  std::vector<Json> elements;
  std::vector<Member> members;
};

void StorageDeleter::operator()(JsonStorage* storage) const noexcept {
  delete storage;
}

namespace {

Status AllocationFailure() noexcept {
  return Status(ErrorCode::kAllocation, "the JSON value cannot be allocated");
}

// RFC 3629: well-formed UTF-8, without overlong forms, surrogates or code
// points above U+10FFFF.
bool IsValidUtf8(std::string_view text) noexcept {
  std::size_t i = 0;
  while (i < text.size()) {
    const auto lead = static_cast<unsigned char>(text[i]);
    if (lead < 0x80U) {
      ++i;
      continue;
    }
    std::size_t length = 0;
    unsigned char low = 0x80U;
    unsigned char high = 0xbfU;
    if (lead >= 0xc2U && lead <= 0xdfU) {
      length = 2;
    } else if (lead >= 0xe0U && lead <= 0xefU) {
      length = 3;
      if (lead == 0xe0U) {
        low = 0xa0U;
      } else if (lead == 0xedU) {
        high = 0x9fU;
      }
    } else if (lead >= 0xf0U && lead <= 0xf4U) {
      length = 4;
      if (lead == 0xf0U) {
        low = 0x90U;
      } else if (lead == 0xf4U) {
        high = 0x8fU;
      }
    } else {
      return false;
    }
    if (text.size() - i < length) {
      return false;
    }
    for (std::size_t k = 1; k < length; ++k) {
      const auto byte = static_cast<unsigned char>(text[i + k]);
      const unsigned char lower = k == 1 ? low : 0x80U;
      const unsigned char upper = k == 1 ? high : 0xbfU;
      if (byte < lower || byte > upper) {
        return false;
      }
    }
    i += length;
  }
  return true;
}

bool KeyLess(const Member& a, const Member& b) noexcept {
  return a.key < b.key;
}

}  // namespace

/// Access to the representation of Json for the functions of this file.
struct JsonAccess {
  static Result<Json> WithStorage(JsonKind kind) noexcept {
    Json value;
    value.kind_ = kind;
    // Arrays and objects count toward the nesting; strings do not.
    value.height_ = kind == JsonKind::kString ? 0 : 1;
    try {
      value.storage_.reset(new JsonStorage());
    } catch (const std::bad_alloc&) {
      return AllocationFailure();
    }
    return value;
  }

  static JsonStorage& Storage(const Json& value) noexcept {
    return *value.storage_;
  }

  static bool IsBigUnsigned(const Json& value) noexcept { return value.flag_; }

  static std::uint64_t Scalar(const Json& value) noexcept {
    return value.scalar_;
  }

  static Json Scalar(JsonKind kind, std::uint64_t scalar) noexcept {
    Json json;
    json.kind_ = kind;
    json.scalar_ = scalar;
    return json;
  }

  static int Height(const Json& value) noexcept { return value.height_; }

  // Raises the height of `parent` for a new element or member `child`.
  static void Raise(Json& parent, const Json& child) noexcept {
    parent.height_ = std::max<std::uint16_t>(
        parent.height_, static_cast<std::uint16_t>(child.height_ + 1));
  }

  // Sets the height of `container` from its elements or members.
  static void Recount(Json& container) noexcept {
    container.height_ = 1;
    for (const Json& element : container.storage_->elements) {
      Raise(container, element);
    }
    for (const Member& member : container.storage_->members) {
      Raise(container, member.value);
    }
  }

  static Json ScalarCopy(const Json& value) noexcept {
    Json copy;
    copy.kind_ = value.kind_;
    copy.flag_ = value.flag_;
    copy.scalar_ = value.scalar_;
    return copy;
  }
};

namespace {

// --- Reading ---------------------------------------------------------------

/// A POSIX locale handle (locale_t).
using LocaleHandle = decltype(uselocale(nullptr));

/// Uses the C locale for the calling thread for its lifetime (POSIX
/// uselocale), restoring the thread's locale after.
class CLocale {
 public:
  CLocale() noexcept {
    // Made once and kept for the life of the process.
    static const LocaleHandle c_locale =
        newlocale(LC_ALL_MASK, "C", static_cast<LocaleHandle>(nullptr));
    if (c_locale != static_cast<LocaleHandle>(nullptr)) {
      previous_ = uselocale(c_locale);
    }
  }
  CLocale(const CLocale&) = delete;
  CLocale& operator=(const CLocale&) = delete;
  CLocale(CLocale&&) = delete;
  CLocale& operator=(CLocale&&) = delete;
  ~CLocale() {
    if (ok()) {
      static_cast<void>(uselocale(previous_));
    }
  }
  [[nodiscard]] bool ok() const noexcept {
    return previous_ != static_cast<LocaleHandle>(nullptr);
  }

 private:
  LocaleHandle previous_ = static_cast<LocaleHandle>(nullptr);
};

/// Sets the floating-point rounding mode to nearest for its lifetime.
class NearestRounding {
 public:
  NearestRounding() noexcept : saved_(std::fegetround()) {
    ok_ = saved_ >= 0 && std::fesetround(FE_TONEAREST) == 0;
  }
  NearestRounding(const NearestRounding&) = delete;
  NearestRounding& operator=(const NearestRounding&) = delete;
  NearestRounding(NearestRounding&&) = delete;
  NearestRounding& operator=(NearestRounding&&) = delete;
  ~NearestRounding() {
    if (saved_ >= 0) {
      static_cast<void>(std::fesetround(saved_));
    }
  }
  [[nodiscard]] bool ok() const noexcept { return ok_; }

 private:
  int saved_;
  bool ok_ = false;
};

/// Builds a Json from the events of nlohmann_json's SAX parser.
class Builder {
 public:
  using Number = nlohmann::json::number_float_t;
  using Integer = nlohmann::json::number_integer_t;
  using Unsigned = nlohmann::json::number_unsigned_t;
  using Text = nlohmann::json::string_t;
  using Binary = nlohmann::json::binary_t;

  bool null() { return Add(Json()); }
  bool boolean(bool value) { return Add(Json::Bool(value)); }
  bool number_integer(Integer value) {
    return Add(Json::Integer(static_cast<std::int64_t>(value)));
  }
  bool number_unsigned(Unsigned value) {
    return Add(Json::Unsigned(static_cast<std::uint64_t>(value)));
  }
  bool number_float(Number value, const Text& literal) {
    if (literal.find_first_of(".eE") == Text::npos) {
      return Fail("an integer is outside [-2^63, 2^64 - 1]");
    }
    Result<Json> number = MakeJsonNumber(static_cast<double>(value));
    if (!number.ok()) {
      return Fail("a number is outside the range of double");
    }
    return Add(std::move(*number));
  }
  bool string(Text& text) {
    Result<Json> value = MakeJsonString(text);
    if (!value.ok()) {
      return Fail(value.status());
    }
    return Add(std::move(*value));
  }
  bool binary(Binary& /*unused*/) { return Fail("binary data is not JSON"); }
  bool start_object(std::size_t /*unused*/) { return Open(JsonKind::kObject); }
  bool key(Text& text) {
    if (!IsValidUtf8(text)) {
      return Fail("a key is not valid UTF-8");
    }
    frames_.back().key = std::move(text);
    return true;
  }
  bool end_object() {
    Frame frame = std::move(frames_.back());
    frames_.pop_back();
    std::vector<Member>& members = JsonAccess::Storage(frame.value).members;
    std::stable_sort(members.begin(), members.end(), KeyLess);
    for (std::size_t i = 1; i < members.size(); ++i) {
      if (members[i - 1].key == members[i].key) {
        return Fail("an object repeats a key");
      }
    }
    return Add(std::move(frame.value));
  }
  bool start_array(std::size_t /*unused*/) { return Open(JsonKind::kArray); }
  bool end_array() {
    Frame frame = std::move(frames_.back());
    frames_.pop_back();
    return Add(std::move(frame.value));
  }
  bool parse_error(std::size_t /*position*/, const std::string& /*token*/,
                   const nlohmann::json::exception& error) {
    if (failure_.ok()) {
      failure_ =
          Status(ErrorCode::kEncoding, error.what(), "nlohmann_json", error.id);
    }
    return false;
  }

  [[nodiscard]] const Status& failure() const noexcept { return failure_; }
  [[nodiscard]] Json TakeRoot() noexcept { return std::move(root_); }

 private:
  struct Frame {
    Json value;
    std::string key;
  };

  bool Fail(std::string_view message) {
    return Fail(Status(ErrorCode::kEncoding, message));
  }
  bool Fail(Status status) {
    if (failure_.ok()) {
      failure_ = std::move(status);
    }
    return false;
  }
  bool Open(JsonKind kind) {
    if (frames_.size() >= static_cast<std::size_t>(kMaxJsonDepth)) {
      return Fail("the nesting is deeper than kMaxJsonDepth");
    }
    Result<Json> container =
        kind == JsonKind::kObject ? MakeJsonObject() : MakeJsonArray();
    if (!container.ok()) {
      return Fail(container.status());
    }
    frames_.emplace_back();
    frames_.back().value = std::move(*container);
    return true;
    // The analyzer loses the storage moved into frames_, which owns it.
    // NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks)
  }
  bool Add(Json value) {
    if (frames_.empty()) {
      root_ = std::move(value);
      return true;
    }
    Frame& top = frames_.back();
    JsonAccess::Raise(top.value, value);
    JsonStorage& storage = JsonAccess::Storage(top.value);
    if (top.value.kind() == JsonKind::kArray) {
      storage.elements.push_back(std::move(value));
    } else {
      storage.members.push_back(Member{std::move(top.key), std::move(value)});
      top.key.clear();
    }
    return true;
  }

  std::vector<Frame> frames_;
  Json root_;
  Status failure_;
};

// --- Writing ---------------------------------------------------------------

void WriteString(std::string_view text, std::string& out) {
  constexpr std::string_view kHex = "0123456789abcdef";
  out.push_back('"');
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    switch (c) {
      case '"':
        out.append("\\\"");
        break;
      case '\\':
        out.append("\\\\");
        break;
      case '\b':
        out.append("\\b");
        break;
      case '\f':
        out.append("\\f");
        break;
      case '\n':
        out.append("\\n");
        break;
      case '\r':
        out.append("\\r");
        break;
      case '\t':
        out.append("\\t");
        break;
      default:
        if (byte < 0x20U) {
          out.append("\\u00");
          out.push_back(kHex[byte >> 4U]);
          out.push_back(kHex[byte & 0xfU]);
        } else {
          out.push_back(c);
        }
    }
  }
  out.push_back('"');
}

template <class T>
void WriteDecimal(T value, std::string& out) {
  std::array<char, 32> buffer{};
  const std::to_chars_result written =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  const std::string_view text(
      buffer.data(), static_cast<std::size_t>(written.ptr - buffer.data()));
  out.append(text);
  if constexpr (std::is_floating_point_v<T>) {
    if (text.find_first_of(".e") == std::string_view::npos) {
      out.append(".0");
    }
  }
}

// Returns false when the nesting is too deep.
bool WriteValue(const Json& value, int depth, std::string& out) {
  switch (value.kind()) {
    case JsonKind::kNull:
      out.append("null");
      return true;
    case JsonKind::kBool:
      out.append(JsonAccess::Scalar(value) != 0 ? "true" : "false");
      return true;
    case JsonKind::kInteger:
      if (JsonAccess::IsBigUnsigned(value)) {
        WriteDecimal(JsonAccess::Scalar(value), out);
      } else {
        WriteDecimal(std::bit_cast<std::int64_t>(JsonAccess::Scalar(value)),
                     out);
      }
      return true;
    case JsonKind::kNumber:
      WriteDecimal(std::bit_cast<double>(JsonAccess::Scalar(value)), out);
      return true;
    case JsonKind::kString:
      WriteString(JsonAccess::Storage(value).text, out);
      return true;
    case JsonKind::kArray: {
      if (depth >= kMaxJsonDepth) {
        return false;
      }
      out.push_back('[');
      bool first = true;
      for (const Json& element : JsonAccess::Storage(value).elements) {
        if (!first) {
          out.push_back(',');
        }
        first = false;
        if (!WriteValue(element, depth + 1, out)) {
          return false;
        }
      }
      out.push_back(']');
      return true;
    }
    case JsonKind::kObject: {
      if (depth >= kMaxJsonDepth) {
        return false;
      }
      out.push_back('{');
      bool first = true;
      for (const Member& member : JsonAccess::Storage(value).members) {
        if (!first) {
          out.push_back(',');
        }
        first = false;
        WriteString(member.key, out);
        out.push_back(':');
        if (!WriteValue(member.value, depth + 1, out)) {
          return false;
        }
      }
      out.push_back('}');
      return true;
    }
  }
  return false;
}

}  // namespace
}  // namespace internal_foundation_io_json

using internal_foundation_io_json::JsonAccess;
using internal_foundation_io_json::JsonStorage;
using internal_foundation_io_json::Member;

Json::Json() noexcept = default;

Json::Json(Json&& other) noexcept
    : kind_(std::exchange(other.kind_, JsonKind::kNull)),
      flag_(std::exchange(other.flag_, false)),
      height_(std::exchange(other.height_, 0)),
      scalar_(std::exchange(other.scalar_, 0)),
      storage_(std::move(other.storage_)) {}

Json& Json::operator=(Json&& other) noexcept {
  if (this != &other) {
    kind_ = std::exchange(other.kind_, JsonKind::kNull);
    flag_ = std::exchange(other.flag_, false);
    height_ = std::exchange(other.height_, 0);
    scalar_ = std::exchange(other.scalar_, 0);
    storage_ = std::move(other.storage_);
  }
  return *this;
}

Json::~Json() = default;

Json Json::Bool(bool value) noexcept {
  Json json;
  json.kind_ = JsonKind::kBool;
  json.scalar_ = value ? 1U : 0U;
  return json;
}

Json Json::Integer(std::int64_t value) noexcept {
  Json json;
  json.kind_ = JsonKind::kInteger;
  json.scalar_ = std::bit_cast<std::uint64_t>(value);
  return json;
}

Json Json::Unsigned(std::uint64_t value) noexcept {
  Json json;
  json.kind_ = JsonKind::kInteger;
  json.flag_ = value > static_cast<std::uint64_t>(
                           std::numeric_limits<std::int64_t>::max());
  json.scalar_ = value;
  return json;
}

Result<Json> MakeJsonNumber(double value) noexcept {
  if (!std::isfinite(value)) {
    return Status(ErrorCode::kInvalidArgument,
                  "JSON cannot hold NaN or an infinity");
  }
  return JsonAccess::Scalar(JsonKind::kNumber,
                            std::bit_cast<std::uint64_t>(value));
}

Result<Json> MakeJsonString(std::string_view text) noexcept {
  if (!internal_foundation_io_json::IsValidUtf8(text)) {
    return Status(ErrorCode::kEncoding, "the string is not valid UTF-8");
  }
  Result<Json> json = JsonAccess::WithStorage(JsonKind::kString);
  if (!json.ok()) {
    return json;
  }
  try {
    JsonAccess::Storage(*json).text.assign(text);
  } catch (const std::exception&) {
    return internal_foundation_io_json::AllocationFailure();
  }
  return json;
}

Result<Json> MakeJsonArray() noexcept {
  return JsonAccess::WithStorage(JsonKind::kArray);
}

Result<Json> MakeJsonObject() noexcept {
  return JsonAccess::WithStorage(JsonKind::kObject);
}

Result<Json> CloneJson(const Json& value) noexcept {
  const JsonKind kind = value.kind();
  switch (kind) {
    case JsonKind::kNull:
    case JsonKind::kBool:
    case JsonKind::kInteger:
    case JsonKind::kNumber:
      return JsonAccess::ScalarCopy(value);
    case JsonKind::kString:
      return MakeJsonString(JsonAccess::Storage(value).text);
    case JsonKind::kArray:
    case JsonKind::kObject:
      break;
  }
  Result<Json> copy = JsonAccess::WithStorage(kind);
  if (!copy.ok()) {
    return copy;
  }
  const JsonStorage& source = JsonAccess::Storage(value);
  JsonStorage& target = JsonAccess::Storage(*copy);
  try {
    if (kind == JsonKind::kArray) {
      target.elements.reserve(source.elements.size());
      for (const Json& element : source.elements) {
        Result<Json> cloned = CloneJson(element);
        if (!cloned.ok()) {
          return cloned.status();
        }
        target.elements.push_back(std::move(*cloned));
      }
    } else {
      target.members.reserve(source.members.size());
      for (const Member& member : source.members) {
        Result<Json> cloned = CloneJson(member.value);
        if (!cloned.ok()) {
          return cloned.status();
        }
        target.members.push_back(Member{member.key, std::move(*cloned)});
      }
    }
  } catch (const std::exception&) {
    return internal_foundation_io_json::AllocationFailure();
  }
  JsonAccess::Recount(*copy);
  return copy;
}

Result<bool> Json::AsBool() const noexcept {
  if (kind_ != JsonKind::kBool) {
    return Status(ErrorCode::kInvalidState, "the value is not a boolean");
  }
  return scalar_ != 0;
}

Result<std::int64_t> Json::AsInt64() const noexcept {
  if (kind_ != JsonKind::kInteger) {
    return Status(ErrorCode::kInvalidState, "the value is not an integer");
  }
  if (flag_) {
    return Status(ErrorCode::kOverflow, "the integer is above 2^63 - 1");
  }
  return std::bit_cast<std::int64_t>(scalar_);
}

Result<std::uint64_t> Json::AsUint64() const noexcept {
  if (kind_ != JsonKind::kInteger) {
    return Status(ErrorCode::kInvalidState, "the value is not an integer");
  }
  if (!flag_ && std::bit_cast<std::int64_t>(scalar_) < 0) {
    return Status(ErrorCode::kOverflow, "the integer is negative");
  }
  return scalar_;
}

Result<double> Json::AsNumber() const noexcept {
  if (kind_ != JsonKind::kNumber) {
    return Status(ErrorCode::kInvalidState, "the value is not a number");
  }
  return std::bit_cast<double>(scalar_);
}

Result<std::string_view> Json::AsString() const noexcept {
  if (kind_ != JsonKind::kString) {
    return Status(ErrorCode::kInvalidState, "the value is not a string");
  }
  return std::string_view(storage_->text);
}

std::size_t Json::size() const noexcept {
  if (kind_ == JsonKind::kArray) {
    return storage_->elements.size();
  }
  if (kind_ == JsonKind::kObject) {
    return storage_->members.size();
  }
  return 0;
}

Result<const Json*> Json::At(std::size_t index) const noexcept {
  if (kind_ != JsonKind::kArray && kind_ != JsonKind::kObject) {
    return Status(ErrorCode::kInvalidState,
                  "the value is not an array or an object");
  }
  if (index >= size()) {
    return Status(ErrorCode::kIndex, "the position is beyond the last");
  }
  if (kind_ == JsonKind::kArray) {
    return &storage_->elements[index];
  }
  return &storage_->members[index].value;
}

Result<std::string_view> Json::KeyAt(std::size_t index) const noexcept {
  if (kind_ != JsonKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  if (index >= size()) {
    return Status(ErrorCode::kIndex, "the position is beyond the last");
  }
  return std::string_view(storage_->members[index].key);
}

Result<const Json*> Json::Find(std::string_view key) const noexcept {
  if (kind_ != JsonKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  const std::vector<Member>& members = storage_->members;
  const auto found = std::lower_bound(
      members.begin(), members.end(), key,
      [](const Member& member, std::string_view k) { return member.key < k; });
  if (found == members.end() || found->key != key) {
    return Status(ErrorCode::kIndex, "the object has no member with this key");
  }
  return &found->value;
}

Status Json::Append(Json&& value) noexcept {
  if (kind_ != JsonKind::kArray) {
    return Status(ErrorCode::kInvalidState, "the value is not an array");
  }
  if (&value == this) {
    return Status(ErrorCode::kInvalidArgument,
                  "an array cannot be appended to itself");
  }
  if (JsonAccess::Height(value) >= kMaxJsonDepth) {
    return Status(ErrorCode::kInvalidArgument,
                  "the nesting would be deeper than kMaxJsonDepth");
  }
  try {
    storage_->elements.push_back(std::move(value));
  } catch (const std::exception&) {
    return internal_foundation_io_json::AllocationFailure();
  }
  JsonAccess::Raise(*this, storage_->elements.back());
  return Status::Ok();
}

Status Json::Set(std::string_view key, Json&& value) noexcept {
  if (kind_ != JsonKind::kObject) {
    return Status(ErrorCode::kInvalidState, "the value is not an object");
  }
  if (&value == this) {
    return Status(ErrorCode::kInvalidArgument,
                  "an object cannot be a member of itself");
  }
  if (JsonAccess::Height(value) >= kMaxJsonDepth) {
    return Status(ErrorCode::kInvalidArgument,
                  "the nesting would be deeper than kMaxJsonDepth");
  }
  if (!internal_foundation_io_json::IsValidUtf8(key)) {
    return Status(ErrorCode::kEncoding, "the key is not valid UTF-8");
  }
  try {
    // `key` may view a key of this object (KeyAt()), which the insertion
    // below can move; only the copy is used after it is made.
    Member member{std::string(key), Json()};
    std::vector<Member>& members = storage_->members;
    const auto by_key = [](const Member& m, std::string_view k) {
      return m.key < k;
    };
    auto found = std::lower_bound(members.begin(), members.end(),
                                  std::string_view(member.key), by_key);
    if (found != members.end() && found->key == member.key) {
      found->value = std::move(value);
      JsonAccess::Recount(*this);
      return Status::Ok();
    }
    // Reserve first so that the insertion cannot fail after the value has
    // been moved.
    members.reserve(members.size() + 1);
    found = std::lower_bound(members.begin(), members.end(),
                             std::string_view(member.key), by_key);
    member.value = std::move(value);
    const auto inserted = members.insert(found, std::move(member));
    JsonAccess::Raise(*this, inserted->value);
  } catch (const std::exception&) {
    return internal_foundation_io_json::AllocationFailure();
  }
  return Status::Ok();
}

bool Json::Equals(const Json& other) const noexcept {
  if (kind_ != other.kind_) {
    return false;
  }
  switch (kind_) {
    case JsonKind::kNull:
      return true;
    case JsonKind::kBool:
    case JsonKind::kNumber:
      return scalar_ == other.scalar_;
    case JsonKind::kInteger:
      return flag_ == other.flag_ && scalar_ == other.scalar_;
    case JsonKind::kString:
      return storage_->text == other.storage_->text;
    case JsonKind::kArray: {
      const std::vector<Json>& a = storage_->elements;
      const std::vector<Json>& b = other.storage_->elements;
      return a.size() == b.size() &&
             std::equal(
                 a.begin(), a.end(), b.begin(),
                 [](const Json& x, const Json& y) { return x.Equals(y); });
    }
    case JsonKind::kObject: {
      const std::vector<Member>& a = storage_->members;
      const std::vector<Member>& b = other.storage_->members;
      return a.size() == b.size() &&
             std::equal(a.begin(), a.end(), b.begin(),
                        [](const Member& x, const Member& y) {
                          return x.key == y.key && x.value.Equals(y.value);
                        });
    }
  }
  return false;
}

Result<Json> ParseJson(std::string_view text) noexcept {
  // nlohmann_json's lexer ends the text at a NUL byte; JSON text holds none
  // (a NUL in a string is escaped).
  if (text.find('\0') != std::string_view::npos) {
    return Status(ErrorCode::kEncoding, "the text holds a NUL byte");
  }
  // The lexer takes the decimal point from the locale and converts numbers
  // with strtod, which rounds in the current rounding mode; numbers are
  // read in the C locale, rounded to nearest, and the caller's locale and
  // mode are restored.
  const internal_foundation_io_json::CLocale locale;
  if (!locale.ok()) {
    return Status(ErrorCode::kInternal, "the C locale cannot be used");
  }
  const internal_foundation_io_json::NearestRounding rounding;
  if (!rounding.ok()) {
    return Status(ErrorCode::kInternal,
                  "the rounding mode cannot be set to nearest");
  }
  try {
    // The lexer calls localeconv(), which need not be safe for concurrent
    // calls; parses take turns (std::mutex::lock may throw, as caught
    // below).
    static std::mutex parse_mutex;
    const std::scoped_lock lock(parse_mutex);
    internal_foundation_io_json::Builder builder;
    const bool parsed = nlohmann::json::sax_parse(
        text, &builder, nlohmann::json::input_format_t::json,
        /*strict=*/true, /*ignore_comments=*/false);
    if (!parsed) {
      if (!builder.failure().ok()) {
        return builder.failure();
      }
      return Status(ErrorCode::kEncoding, "the text is not JSON");
    }
    return builder.TakeRoot();
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_json::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_json::AllocationFailure();
  } catch (const std::exception& error) {
    return Status(ErrorCode::kInternal, error.what(), "nlohmann_json");
  }
}

Result<std::string> WriteJson(const Json& value) noexcept {
  try {
    std::string out;
    if (!internal_foundation_io_json::WriteValue(value, 0, out)) {
      // Not reached: no value nests deeper than kMaxJsonDepth.
      return Status(ErrorCode::kInternal,
                    "the nesting is deeper than kMaxJsonDepth");
    }
    return out;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the text cannot be allocated");
  }
}

Result<Json> ReadJsonFile(const std::filesystem::path& path,
                          std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return ParseJson(*text);
}

Status WriteJsonFile(const std::filesystem::path& path,
                     const Json& value) noexcept {
  Result<std::string> text = WriteJson(value);
  if (!text.ok()) {
    return text.status();
  }
  try {
    text->push_back('\n');
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the text cannot be allocated");
  }
  return WriteTextFile(path, *text);
}

}  // namespace imce
