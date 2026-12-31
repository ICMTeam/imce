// SPDX-License-Identifier: Apache-2.0
// Rendering configurations and help (config.h).
#include <cstddef>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "config_internal.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"
#include "imce/foundation/io/json.h"

namespace imce {
namespace internal_foundation_io_config {
namespace {

constexpr std::string_view kRedacted = "<redacted>";

// Throws std::bad_alloc for a failed allocation of a Json result.
template <typename T>
T Take(Result<T>&& result) {
  if (!result.ok()) {
    throw std::bad_alloc();  // Values are valid: only allocation fails.
  }
  return std::move(*result);
}

void Check(const Status& status) {
  if (!status.ok()) {
    throw std::bad_alloc();
  }
}

Json LeafJson(const KeySpec& spec, const Value& value,
              ConfigRedaction redaction) {
  if (spec.sensitive && redaction != ConfigRedaction::kReveal) {
    return Take(MakeJsonString(kRedacted));
  }
  switch (spec.type) {
    case ConfigType::kBool:
      return Json::Bool(value.boolean);
    case ConfigType::kInteger:
      return Json::Integer(value.integer);
    case ConfigType::kNumber:
      return Take(MakeJsonNumber(value.number));
    case ConfigType::kString:
    case ConfigType::kChoice:
      return Take(MakeJsonString(value.text));
  }
  return {};
}

// The object of the keys [first, last), which all start with `prefix`
// (empty or ending in '.'); keys sharing a section are contiguous in byte
// order.
Json BuildObject(const ConfigData& data, std::size_t first, std::size_t last,
                 std::size_t prefix, ConfigRedaction redaction) {
  Json object = Take(MakeJsonObject());
  std::size_t i = first;
  while (i < last) {
    const std::string_view key = data.schema.keys[i].key;
    const std::size_t dot = key.find('.', prefix);
    const std::string_view segment = key.substr(prefix, dot - prefix);
    if (dot == std::string_view::npos) {
      Check(object.Set(segment, LeafJson(data.schema.keys[i],
                                         data.slots[i].value, redaction)));
      ++i;
      continue;
    }
    const std::string_view section = key.substr(0, dot + 1);
    std::size_t end = i + 1;
    while (end < last &&
           std::string_view(data.schema.keys[end].key).starts_with(section)) {
      ++end;
    }
    Check(object.Set(segment, BuildObject(data, i, end, dot + 1, redaction)));
    i = end;
  }
  return object;
}

void AppendOrigin(const ConfigOrigin& origin, std::string& out) {
  switch (origin.source) {
    case ConfigSource::kDefault:
      out += "default";
      return;
    case ConfigSource::kText:
      out += "text ";
      out += Take(WriteJson(Take(MakeJsonString(origin.name))));
      out += " line ";
      out += std::to_string(origin.line);
      out += " column ";
      out += std::to_string(origin.column);
      return;
    case ConfigSource::kCommandLine:
      out += "command line argument ";
      out += std::to_string(origin.argument);
      return;
  }
}

void AppendHelpForm(const KeySpec& spec, std::string& out) {
  switch (spec.type) {
    case ConfigType::kBool:
      out += "[=true|false]";
      return;
    case ConfigType::kInteger:
      out += "=<integer>";
      return;
    case ConfigType::kNumber:
      out += "=<number>";
      return;
    case ConfigType::kString:
      out += "=<string>";
      return;
    case ConfigType::kChoice:
      out += "=<choice>";
      return;
  }
}

void AppendHelpRule(const KeySpec& spec, std::string& out) {
  Value low;
  Value high;
  switch (spec.type) {
    case ConfigType::kBool:
      out += "boolean";
      return;
    case ConfigType::kInteger:
      low.integer = spec.integer_minimum;
      high.integer = spec.integer_maximum;
      out += "integer in [";
      break;
    case ConfigType::kNumber:
      low.number = spec.number_minimum;
      high.number = spec.number_maximum;
      out += "number in [";
      break;
    case ConfigType::kString:
      out += "string of at most ";
      out += std::to_string(spec.maximum_bytes);
      out += " bytes";
      return;
    case ConfigType::kChoice:
      out += "one of ";
      for (std::size_t i = 0; i < spec.choices.size(); ++i) {
        out += i == 0 ? "" : ", ";
        out += spec.choices[i];
      }
      return;
  }
  AppendValueText(spec, low, out);
  out += ", ";
  AppendValueText(spec, high, out);
  out += ']';
}

std::string_view TypeName(ConfigType type) noexcept {
  switch (type) {
    case ConfigType::kBool:
      return "boolean";
    case ConfigType::kInteger:
      return "integer";
    case ConfigType::kNumber:
      return "number";
    case ConfigType::kString:
      return "string";
    case ConfigType::kChoice:
      return "choice";
  }
  return "";
}

void AppendHelpBlock(const KeySpec& spec, std::string& out) {
  out += "  --";
  out += spec.key;
  AppendHelpForm(spec, out);
  out += "\n      ";
  out += spec.help;
  out += "\n      ";
  if (spec.sensitive) {
    out += "sensitive ";
    out += TypeName(spec.type);
    out += "; default hidden";
  } else {
    AppendHelpRule(spec, out);
    out += "; default ";
    Value value;
    value.boolean = spec.bool_default;
    value.integer = spec.integer_default;
    value.number = spec.number_default;
    value.text = spec.string_default;
    AppendValueText(spec, value, out);
  }
  out += '\n';
  if (spec.deprecated) {
    out += "      deprecated: ";
    out += spec.deprecation;
    out += '\n';
  }
}

}  // namespace
}  // namespace internal_foundation_io_config

Result<std::string> WriteConfigJson(const Config& config,
                                    ConfigRedaction redaction) noexcept {
  using internal_foundation_io_config::Access;
  using internal_foundation_io_config::ConfigData;
  try {
    const ConfigData& data = *Access::Data(config);
    const Json object = internal_foundation_io_config::BuildObject(
        data, 0, data.schema.keys.size(), 0, redaction);
    return WriteJson(object);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_config::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_config::AllocationFailure();
  }
}

Result<std::string> RenderConfig(const Config& config,
                                 ConfigRedaction redaction) noexcept {
  using internal_foundation_io_config::Access;
  using internal_foundation_io_config::ConfigData;
  using internal_foundation_io_config::KeySpec;
  try {
    const ConfigData& data = *Access::Data(config);
    std::string out;
    for (std::size_t i = 0; i < data.schema.keys.size(); ++i) {
      const KeySpec& spec = data.schema.keys[i];
      out += spec.key;
      out += " = ";
      if (spec.sensitive && redaction != ConfigRedaction::kReveal) {
        out += internal_foundation_io_config::kRedacted;
      } else {
        internal_foundation_io_config::AppendValueText(
            spec, data.slots[i].value, out);
      }
      out += " (";
      internal_foundation_io_config::AppendOrigin(data.slots[i].origin, out);
      out += ")\n";
    }
    return out;
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_config::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_config::AllocationFailure();
  }
}

Result<std::string> RenderConfigHelp(const ConfigSchema& schema) noexcept {
  using internal_foundation_io_config::Access;
  using internal_foundation_io_config::KeySpec;
  try {
    std::string out = "Options:\n  --help\n      Show this help.\n";
    if (const auto* data = Access::Schema(schema); data != nullptr) {
      for (const KeySpec& spec : data->keys) {
        internal_foundation_io_config::AppendHelpBlock(spec, out);
      }
    }
    return out;
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_config::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_config::AllocationFailure();
  }
}

}  // namespace imce
