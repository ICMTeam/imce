// SPDX-License-Identifier: Apache-2.0
// Internal data and helpers of foundation.io config (config.h): the schema
// and configuration data behind the public classes, UTF-8 checks, number
// tokens, and the staged changes an input makes before it is committed.
#ifndef IMCE_FOUNDATION_IO_CONFIG_SRC_CONFIG_INTERNAL_H_
#define IMCE_FOUNDATION_IO_CONFIG_SRC_CONFIG_INTERNAL_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce::internal_foundation_io_config {

// One declared key.
struct KeySpec {
  std::string key;
  ConfigType type = ConfigType::kBool;
  std::string help;
  bool sensitive = false;
  bool deprecated = false;
  std::string deprecation;
  bool bool_default = false;
  std::int64_t integer_default = 0;
  std::int64_t integer_minimum = 0;
  std::int64_t integer_maximum = 0;
  double number_default = 0.0;
  double number_minimum = 0.0;
  double number_maximum = 0.0;
  std::string string_default;  // string and choice keys.
  std::size_t maximum_bytes = 0;
  std::vector<std::string> choices;
};

struct SchemaData {
  std::vector<KeySpec> keys;  // in increasing byte order of key.
};

// A value of any type; the key's type says which member holds it.
struct Value {
  bool boolean = false;
  std::int64_t integer = 0;
  double number = 0.0;
  std::string text;
};

struct Slot {
  Value value;
  ConfigOrigin origin;
};

struct ConfigData {
  SchemaData schema;
  std::vector<Slot> slots;  // one per key, in the schema's order.
  std::vector<ConfigNotice> notices;
};

// A value an input gives to a key, staged until the whole input is valid.
struct Change {
  std::size_t index = 0;  // of the key in the schema.
  Value value;
  ConfigOrigin origin;
};

struct Access {
  static SchemaData* Schema(ConfigSchema& schema) noexcept {
    return schema.data_.get();
  }
  static const SchemaData* Schema(const ConfigSchema& schema) noexcept {
    return schema.data_.get();
  }
  // A configuration with no data yet.
  static Config Empty() noexcept { return {}; }
  static void Reset(Config& config, ConfigData* data) noexcept {
    config.data_.reset(data);
  }
  static ConfigData* Data(Config& config) noexcept {
    return config.data_.get();
  }
  static const ConfigData* Data(const Config& config) noexcept {
    return config.data_.get();
  }
};

// The offset of the first byte of `text` that does not start or continue
// a well-formed UTF-8 character (RFC 3629: no overlong forms, surrogates
// or values above U+10FFFF), or text.size() when there is none.
[[nodiscard]] std::size_t FindInvalidUtf8(std::string_view text) noexcept;

// The length of the longest prefix of `text` of at most `limit` bytes that
// ends at a character boundary of valid UTF-8 `text`.
[[nodiscard]] std::size_t CutUtf8(std::string_view text,
                                  std::size_t limit) noexcept;

// Whether `segment` is a key segment: [a-z][a-z0-9_]*.
[[nodiscard]] bool IsKeySegment(std::string_view segment) noexcept;

// The index of `key` in the schema, or keys.size().
[[nodiscard]] std::size_t FindKey(const SchemaData& schema,
                                  std::string_view key) noexcept;

// Whether `prefix` (without a trailing '.') is a section of some key.
[[nodiscard]] bool IsSection(const SchemaData& schema,
                             std::string_view prefix) noexcept;

enum class NumberKind : std::uint8_t { kInteger, kDecimal };

// A number token of the grammar of config.h at text[begin...]: `end` is
// one past its last byte; on failure `ok` is false and `end` is the offset
// of the first byte that breaks the grammar.
struct NumberScan {
  bool ok = false;
  NumberKind kind = NumberKind::kInteger;
  std::size_t end = 0;
};
[[nodiscard]] NumberScan ScanNumber(std::string_view text,
                                    std::size_t begin) noexcept;

// Converts a valid number token for a key of type kInteger or kNumber
// into `value`: kNone, kWrongType (a decimal token for an integer key),
// kIntegerOverflow or kNumberRange.
[[nodiscard]] ConfigRefusal ConvertNumber(std::string_view token,
                                          NumberKind kind, ConfigType type,
                                          Value& value) noexcept;

// Checks a converted or given value against the key's bounds, length or
// choices: kNone, kOutOfBounds, kStringTooLong or kNotAChoice. `value`
// of a string key must be valid UTF-8.
[[nodiscard]] ConfigRefusal CheckValue(const KeySpec& spec,
                                       const Value& value) noexcept;

// A refusal with its location, before it is turned into a Status.
struct Refusal {
  ConfigRefusal refusal = ConfigRefusal::kNone;
  std::string_view key;  // views the input or the schema.
  std::size_t line = 0;
  std::size_t column = 0;
  std::size_t argument = 0;
};

// The kConfiguration Status of a refusal, its diagnostic written when
// `diagnostic` is not null. The message names the refusal, the source and
// position and a JSON-escaped excerpt of the key; never a value.
[[nodiscard]] Status Refuse(const Refusal& refusal,
                            std::string_view source_name,
                            ConfigDiagnostic* diagnostic) noexcept;

// Applies validated changes to a copy of the data and swaps it in: the
// configuration is unchanged when the copy cannot be allocated. A change
// replaces a slot only when its source ranks at least the slot's;
// `notices` are appended.
[[nodiscard]] Status Commit(ConfigData& data, std::vector<Change>& changes,
                            std::vector<ConfigNotice>& notices) noexcept;

// The value of a slot as canonical JSON text (strings JSON-escaped and
// quoted, numbers as WriteJson writes them), appended to `out`.
// Throws std::bad_alloc.
void AppendValueText(const KeySpec& spec, const Value& value, std::string& out);

// The status of a failed allocation.
[[nodiscard]] Status AllocationFailure() noexcept;

}  // namespace imce::internal_foundation_io_config

#endif  // IMCE_FOUNDATION_IO_CONFIG_SRC_CONFIG_INTERNAL_H_
