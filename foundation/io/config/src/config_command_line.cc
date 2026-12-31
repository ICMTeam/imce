// SPDX-License-Identifier: Apache-2.0
// Reading command lines (config.h): every argument is checked against the
// schema and staged; the values are committed only when the whole command
// line is accepted.
#include <cstddef>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config_internal.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce {
namespace internal_foundation_io_config {
namespace {

class CommandLineReader {
 public:
  CommandLineReader(const SchemaData& schema,
                    std::span<const std::string_view> arguments,
                    bool takes_rest)
      : schema_(schema),
        arguments_(arguments),
        takes_rest_(takes_rest),
        seen_(schema.keys.size(), false) {}

  // Reads every argument; false with refusal() set when refused. Throws
  // std::bad_alloc.
  bool Read() {
    if (!CheckLimits()) {
      return false;
    }
    bool options = true;
    for (std::size_t i = 0; i < arguments_.size(); ++i) {
      const std::string_view argument = arguments_[i];
      if (!options) {
        if (!Positional(i)) {
          return false;
        }
      } else if (argument == "--") {
        options = false;
      } else if (argument.starts_with("--")) {
        if (!Option(i)) {
          return false;
        }
      } else if (argument.starts_with('-') && argument != "-") {
        return Fail(ConfigRefusal::kShortOption, i, 1);
      } else if (!Positional(i)) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] const Refusal& refusal() const noexcept { return refusal_; }
  std::vector<Change>& changes() noexcept { return changes_; }
  std::vector<ConfigNotice>& notices() noexcept { return notices_; }
  CommandLineRest& rest() noexcept { return rest_; }

 private:
  bool Fail(ConfigRefusal refusal, std::size_t argument, std::size_t column,
            std::string_view key = {}) noexcept {
    refusal_.refusal = refusal;
    refusal_.argument = argument;
    refusal_.column = column;
    refusal_.key = key;
    return false;
  }

  // The count, the length and the encoding of every argument, before any
  // other check.
  bool CheckLimits() noexcept {
    if (arguments_.size() > kMaxConfigArguments) {
      return Fail(ConfigRefusal::kTooLarge, kMaxConfigArguments, 1);
    }
    for (std::size_t i = 0; i < arguments_.size(); ++i) {
      if (arguments_[i].size() > kMaxConfigBytes) {
        return Fail(ConfigRefusal::kTooLarge, i, 1);
      }
      const std::size_t invalid = FindInvalidUtf8(arguments_[i]);
      if (invalid != arguments_[i].size()) {
        return Fail(ConfigRefusal::kInvalidUtf8, i, invalid + 1);
      }
    }
    return true;
  }

  bool Positional(std::size_t i) {
    if (!takes_rest_) {
      return Fail(ConfigRefusal::kUnexpectedValue, i, 1);
    }
    rest_.positional.emplace_back(arguments_[i]);
    return true;
  }

  bool Help(std::size_t i, bool has_value) noexcept {
    if (has_value || !takes_rest_) {
      return Fail(ConfigRefusal::kUnexpectedValue, i, 3, "help");
    }
    if (rest_.help) {
      return Fail(ConfigRefusal::kDuplicateKey, i, 3, "help");
    }
    rest_.help = true;
    return true;
  }

  // Reads the option "--NAME[=VALUE]" at arguments_[i]; may take the next
  // argument as its value, advancing i.
  bool Option(std::size_t& i) {
    const std::string_view argument = arguments_[i];
    const std::size_t equals = argument.find('=');
    const std::string_view name = argument.substr(2, equals - 2);
    const bool has_value = equals != std::string_view::npos;
    if (name.size() > kMaxConfigKeyBytes) {
      return Fail(ConfigRefusal::kKeyTooLong, i, 3, name);
    }
    if (name == "help") {
      return Help(i, has_value);
    }
    const std::size_t index = FindKey(schema_, name);
    if (index == schema_.keys.size()) {
      return Fail(ConfigRefusal::kUnknownKey, i, 3, name);
    }
    const KeySpec& spec = schema_.keys[index];
    if (seen_[index]) {
      return Fail(ConfigRefusal::kDuplicateKey, i, 3, spec.key);
    }
    seen_[index] = true;
    const std::size_t option = i;
    std::string_view value;
    std::size_t value_argument = i;
    std::size_t value_column = equals + 2;
    if (has_value) {
      value = argument.substr(equals + 1);
    } else if (spec.type == ConfigType::kBool) {
      value = "true";
    } else if (i + 1 < arguments_.size()) {
      value_argument = ++i;
      value_column = 1;
      value = arguments_[i];
    } else {
      return Fail(ConfigRefusal::kMissingValue, i, argument.size() + 1,
                  spec.key);
    }
    return Assign(index, option, value, value_argument, value_column);
  }

  bool Assign(std::size_t index, std::size_t option, std::string_view text,
              std::size_t argument, std::size_t column) {
    const KeySpec& spec = schema_.keys[index];
    Value value;
    const ConfigRefusal parsed = Parse(spec, text, value);
    if (parsed != ConfigRefusal::kNone) {
      return Fail(parsed, argument, column, spec.key);
    }
    const ConfigRefusal check = CheckValue(spec, value);
    if (check != ConfigRefusal::kNone) {
      return Fail(check, argument, column, spec.key);
    }
    ConfigOrigin origin;
    origin.source = ConfigSource::kCommandLine;
    origin.argument = option;
    if (spec.deprecated) {
      notices_.push_back(ConfigNotice{spec.key, origin, spec.deprecation});
    }
    changes_.push_back(Change{index, std::move(value), std::move(origin)});
    return true;
  }

  // Reads a value's text as the key's type; throws std::bad_alloc.
  static ConfigRefusal Parse(const KeySpec& spec, std::string_view text,
                             Value& value) {
    switch (spec.type) {
      case ConfigType::kBool:
        if (text != "true" && text != "false") {
          return ConfigRefusal::kWrongType;
        }
        value.boolean = text == "true";
        return ConfigRefusal::kNone;
      case ConfigType::kInteger:
      case ConfigType::kNumber: {
        const NumberScan scan = ScanNumber(text, 0);
        if (!scan.ok || scan.end != text.size()) {
          return ConfigRefusal::kWrongType;
        }
        return ConvertNumber(text, scan.kind, spec.type, value);
      }
      case ConfigType::kString:
        if (text.size() > spec.maximum_bytes) {
          return ConfigRefusal::kStringTooLong;
        }
        value.text = std::string(text);
        return ConfigRefusal::kNone;
      case ConfigType::kChoice:
        if (text.size() > kMaxConfigTextBytes) {
          return ConfigRefusal::kNotAChoice;
        }
        value.text = std::string(text);
        return ConfigRefusal::kNone;
    }
    return ConfigRefusal::kNone;
  }

  const SchemaData& schema_;
  std::span<const std::string_view> arguments_;
  bool takes_rest_;
  std::vector<bool> seen_;
  Refusal refusal_;
  std::vector<Change> changes_;
  std::vector<ConfigNotice> notices_;
  CommandLineRest rest_;
};

Status ApplyChecked(ConfigData& data,
                    std::span<const std::string_view> arguments,
                    CommandLineRest* rest, ConfigDiagnostic* diagnostic) {
  CommandLineReader reader(data.schema, arguments, rest != nullptr);
  if (!reader.Read()) {
    return Refuse(reader.refusal(), {}, diagnostic);
  }
  CommandLineRest taken = std::move(reader.rest());
  Status committed = Commit(data, reader.changes(), reader.notices());
  if (!committed.ok()) {
    return committed;
  }
  if (rest != nullptr) {
    *rest = std::move(taken);
  }
  if (diagnostic != nullptr) {
    *diagnostic = ConfigDiagnostic();
  }
  return committed;
}

}  // namespace
}  // namespace internal_foundation_io_config

Status ApplyCommandLine(Config& config,
                        std::span<const std::string_view> arguments,
                        CommandLineRest* rest,
                        ConfigDiagnostic* diagnostic) noexcept {
  try {
    return internal_foundation_io_config::ApplyChecked(
        *internal_foundation_io_config::Access::Data(config), arguments, rest,
        diagnostic);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_config::AllocationFailure();
  } catch (const std::length_error&) {
    return internal_foundation_io_config::AllocationFailure();
  }
}

}  // namespace imce
