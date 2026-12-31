// SPDX-License-Identifier: Apache-2.0
// ConfigSchema and Config of foundation.io config (config.h).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config_internal.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce {
namespace internal_foundation_io_config {

void SchemaDeleter::operator()(SchemaData* data) const noexcept { delete data; }

void ConfigDeleter::operator()(ConfigData* data) const noexcept { delete data; }

namespace {

Status Invalid(std::string_view message) noexcept {
  return Status(ErrorCode::kInvalidArgument, message);
}

// Whether `key` is of the key grammar of config.h.
bool IsKey(std::string_view key) noexcept {
  if (key.empty() || key.size() > kMaxConfigKeyBytes) {
    return false;
  }
  std::size_t segments = 0;
  std::size_t begin = 0;
  while (true) {
    const std::size_t dot = key.find('.', begin);
    const std::string_view segment = key.substr(begin, dot - begin);
    if (!IsKeySegment(segment) || ++segments > kMaxConfigSegments) {
      return false;
    }
    if (dot == std::string_view::npos) {
      return true;
    }
    begin = dot + 1;
  }
}

// Whether `text` is valid UTF-8 of at most kMaxConfigTextBytes bytes with
// no byte below 0x20.
bool IsPlainText(std::string_view text) noexcept {
  return text.size() <= kMaxConfigTextBytes &&
         FindInvalidUtf8(text) == text.size() &&
         std::none_of(text.begin(), text.end(), [](char c) {
           return static_cast<unsigned char>(c) < 0x20U;
         });
}

// Checks the key and the options common to every type.
Status CheckCommon(const SchemaData& schema, std::string_view key,
                   std::string_view help,
                   const ConfigKeyOptions& options) noexcept {
  if (!IsKey(key)) {
    return Invalid("the key is not of the key grammar");
  }
  if (key == "help") {
    return Invalid("the key \"help\" is reserved");
  }
  if (FindKey(schema, key) != schema.keys.size()) {
    return Invalid("the key is already declared");
  }
  if (IsSection(schema, key)) {
    return Invalid("the key is a section of a declared key");
  }
  for (std::size_t dot = key.find('.'); dot != std::string_view::npos;
       dot = key.find('.', dot + 1)) {
    if (FindKey(schema, key.substr(0, dot)) != schema.keys.size()) {
      return Invalid("a section of the key is a declared key");
    }
  }
  if (schema.keys.size() >= kMaxConfigKeys) {
    return Invalid("the schema holds kMaxConfigKeys keys");
  }
  if (!IsPlainText(help)) {
    return Invalid("the help text is not plain UTF-8 text");
  }
  if (!IsPlainText(options.deprecation)) {
    return Invalid("the deprecation note is not plain UTF-8 text");
  }
  return Status::Ok();
}

// Inserts a checked key in byte order.
Status Insert(SchemaData& schema, KeySpec&& spec) noexcept {
  try {
    const auto it = std::lower_bound(
        schema.keys.begin(), schema.keys.end(), spec.key,
        [](const KeySpec& a, const std::string& k) { return a.key < k; });
    schema.keys.insert(it, std::move(spec));
    return Status::Ok();
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

// A spec with the common fields filled; throws std::bad_alloc.
KeySpec MakeSpec(std::string_view key, ConfigType type, std::string_view help,
                 const ConfigKeyOptions& options) {
  KeySpec spec;
  spec.key = std::string(key);
  spec.type = type;
  spec.help = std::string(help);
  spec.sensitive = options.sensitive;
  spec.deprecated = !options.deprecation.empty();
  spec.deprecation = std::string(options.deprecation);
  return spec;
}

Status CheckChoices(std::string_view default_value,
                    std::span<const std::string_view> choices) noexcept {
  if (choices.empty() || choices.size() > kMaxConfigChoices) {
    return Invalid("a choice key needs 1 to kMaxConfigChoices choices");
  }
  for (std::size_t i = 0; i < choices.size(); ++i) {
    if (choices[i].empty() || !IsPlainText(choices[i])) {
      return Invalid("a choice is empty or not plain UTF-8 text");
    }
    const auto earlier = choices.first(i);
    if (std::find(earlier.begin(), earlier.end(), choices[i]) !=
        earlier.end()) {
      return Invalid("a choice is repeated");
    }
  }
  if (std::find(choices.begin(), choices.end(), default_value) ==
      choices.end()) {
    return Invalid("the default is not one of the choices");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_foundation_io_config

using internal_foundation_io_config::Access;
using internal_foundation_io_config::AllocationFailure;
using internal_foundation_io_config::CheckCommon;
using internal_foundation_io_config::ConfigData;
using internal_foundation_io_config::FindKey;
using internal_foundation_io_config::Invalid;
using internal_foundation_io_config::KeySpec;
using internal_foundation_io_config::MakeSpec;
using internal_foundation_io_config::SchemaData;
using internal_foundation_io_config::Slot;

ConfigSchema::ConfigSchema() noexcept = default;
ConfigSchema::ConfigSchema(ConfigSchema&& other) noexcept = default;
ConfigSchema& ConfigSchema::operator=(ConfigSchema&& other) noexcept = default;
ConfigSchema::~ConfigSchema() = default;

std::size_t ConfigSchema::size() const noexcept {
  return data_ ? data_->keys.size() : 0;
}

namespace {

// Ensures the schema has data, then checks and inserts a key made by
// `make` (which may throw std::bad_alloc).
template <typename Make>
Status AddKey(
    std::unique_ptr<SchemaData, internal_foundation_io_config::SchemaDeleter>&
        data,
    std::string_view key, std::string_view help,
    const ConfigKeyOptions& options, Make make) noexcept {
  try {
    if (!data) {
      data.reset(new SchemaData());
    }
    if (Status s = CheckCommon(*data, key, help, options); !s.ok()) {
      return s;
    }
    return internal_foundation_io_config::Insert(*data, make());
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

}  // namespace

Status ConfigSchema::AddBool(std::string_view key, bool default_value,
                             std::string_view help,
                             ConfigKeyOptions options) noexcept {
  return AddKey(data_, key, help, options, [&] {
    KeySpec spec = MakeSpec(key, ConfigType::kBool, help, options);
    spec.bool_default = default_value;
    return spec;
  });
}

Status ConfigSchema::AddInteger(std::string_view key,
                                std::int64_t default_value,
                                std::int64_t minimum, std::int64_t maximum,
                                std::string_view help,
                                ConfigKeyOptions options) noexcept {
  if (minimum > maximum) {
    return Invalid("the bounds are not ordered");
  }
  if (default_value < minimum || default_value > maximum) {
    return Invalid("the default is outside the bounds");
  }
  return AddKey(data_, key, help, options, [&] {
    KeySpec spec = MakeSpec(key, ConfigType::kInteger, help, options);
    spec.integer_default = default_value;
    spec.integer_minimum = minimum;
    spec.integer_maximum = maximum;
    return spec;
  });
}

Status ConfigSchema::AddNumber(std::string_view key, double default_value,
                               double minimum, double maximum,
                               std::string_view help,
                               ConfigKeyOptions options) noexcept {
  if (!std::isfinite(minimum) || !std::isfinite(maximum) ||
      !std::isfinite(default_value)) {
    return Invalid("a bound or the default is not finite");
  }
  if (minimum > maximum) {
    return Invalid("the bounds are not ordered");
  }
  if (default_value < minimum || default_value > maximum) {
    return Invalid("the default is outside the bounds");
  }
  return AddKey(data_, key, help, options, [&] {
    KeySpec spec = MakeSpec(key, ConfigType::kNumber, help, options);
    spec.number_default = default_value;
    spec.number_minimum = minimum;
    spec.number_maximum = maximum;
    return spec;
  });
}

Status ConfigSchema::AddString(std::string_view key,
                               std::string_view default_value,
                               std::size_t maximum_bytes, std::string_view help,
                               ConfigKeyOptions options) noexcept {
  if (maximum_bytes > kMaxConfigStringBytes) {
    return Invalid("the largest length is above kMaxConfigStringBytes");
  }
  if (default_value.size() > maximum_bytes) {
    return Invalid("the default is longer than the largest length");
  }
  if (internal_foundation_io_config::FindInvalidUtf8(default_value) !=
      default_value.size()) {
    return Invalid("the default is not valid UTF-8");
  }
  return AddKey(data_, key, help, options, [&] {
    KeySpec spec = MakeSpec(key, ConfigType::kString, help, options);
    spec.string_default = std::string(default_value);
    spec.maximum_bytes = maximum_bytes;
    return spec;
  });
}

Status ConfigSchema::AddChoice(std::string_view key,
                               std::string_view default_value,
                               std::span<const std::string_view> choices,
                               std::string_view help,
                               ConfigKeyOptions options) noexcept {
  if (Status s =
          internal_foundation_io_config::CheckChoices(default_value, choices);
      !s.ok()) {
    return s;
  }
  return AddKey(data_, key, help, options, [&] {
    KeySpec spec = MakeSpec(key, ConfigType::kChoice, help, options);
    spec.string_default = std::string(default_value);
    spec.choices.assign(choices.begin(), choices.end());
    return spec;
  });
}

Config::Config() noexcept = default;
Config::Config(Config&& other) noexcept = default;
Config& Config::operator=(Config&& other) noexcept = default;
Config::~Config() = default;

Result<Config> MakeConfig(const ConfigSchema& schema) noexcept {
  try {
    Config config = Access::Empty();
    Access::Reset(config, new ConfigData());
    ConfigData& data = *Access::Data(config);
    if (const SchemaData* source = Access::Schema(schema); source != nullptr) {
      data.schema = *source;
    }
    std::vector<Slot>& slots = data.slots;
    slots.reserve(data.schema.keys.size());
    for (const KeySpec& spec : data.schema.keys) {
      Slot slot;
      slot.value.boolean = spec.bool_default;
      slot.value.integer = spec.integer_default;
      slot.value.number = spec.number_default;
      slot.value.text = spec.string_default;
      slots.push_back(std::move(slot));
    }
    return config;
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

namespace {

// The slot of `key` if it has type `type` (kString also matches kChoice).
Result<const Slot*> FindSlot(const ConfigData& data, std::string_view key,
                             ConfigType type) noexcept {
  const std::size_t index = FindKey(data.schema, key);
  if (index == data.schema.keys.size()) {
    return Status(ErrorCode::kInvalidArgument, "the key is not in the schema");
  }
  const ConfigType actual = data.schema.keys[index].type;
  const bool matches = actual == type || (type == ConfigType::kString &&
                                          actual == ConfigType::kChoice);
  if (!matches) {
    return Status(ErrorCode::kInvalidState, "the key has another type");
  }
  return &data.slots[index];
}

}  // namespace

Result<bool> Config::GetBool(std::string_view key) const noexcept {
  Result<const Slot*> slot = FindSlot(*data_, key, ConfigType::kBool);
  if (!slot.ok()) {
    return slot.status();
  }
  return (*slot)->value.boolean;
}

Result<std::int64_t> Config::GetInteger(std::string_view key) const noexcept {
  Result<const Slot*> slot = FindSlot(*data_, key, ConfigType::kInteger);
  if (!slot.ok()) {
    return slot.status();
  }
  return (*slot)->value.integer;
}

Result<double> Config::GetNumber(std::string_view key) const noexcept {
  Result<const Slot*> slot = FindSlot(*data_, key, ConfigType::kNumber);
  if (!slot.ok()) {
    return slot.status();
  }
  return (*slot)->value.number;
}

Result<std::string_view> Config::GetString(
    std::string_view key) const noexcept {
  Result<const Slot*> slot = FindSlot(*data_, key, ConfigType::kString);
  if (!slot.ok()) {
    return slot.status();
  }
  return std::string_view((*slot)->value.text);
}

Result<ConfigOrigin> Config::OriginOf(std::string_view key) const noexcept {
  const std::size_t index = FindKey(data_->schema, key);
  if (index == data_->schema.keys.size()) {
    return Status(ErrorCode::kInvalidArgument, "the key is not in the schema");
  }
  try {
    return ConfigOrigin(data_->slots[index].origin);
  } catch (const std::bad_alloc&) {
    return AllocationFailure();
  } catch (const std::length_error&) {
    return AllocationFailure();
  }
}

const std::vector<ConfigNotice>& Config::notices() const noexcept {
  return data_->notices;
}

}  // namespace imce
