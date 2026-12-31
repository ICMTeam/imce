// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.io.config.no_exceptions:
// the public header of foundation.io config, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8).
#include <span>
#include <string_view>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  ConfigSchema schema;
  static constexpr std::string_view kChoices[] = {"a", "b"};
  if (!schema.AddBool("b", false, "h").ok() ||
      !schema.AddInteger("i", 0, 0, 1, "h").ok() ||
      !schema.AddNumber("n", 0.0, 0.0, 1.0, "h").ok() ||
      !schema.AddString("s", "", 4, "h", {.sensitive = true, .deprecation = {}})
           .ok() ||
      !schema.AddChoice("c", "a", kChoices, "h", {.deprecation = "d"}).ok() ||
      schema.size() != 5) {
    return Status(ErrorCode::kInternal, "schema");
  }
  Result<Config> config = MakeConfig(schema);
  if (!config.ok()) {
    return config.status();
  }
  ConfigDiagnostic diagnostic;
  CommandLineRest rest;
  const std::string_view args[] = {"--b"};
  if (!ApplyConfigText(*config, "{}", "x", &diagnostic).ok() ||
      !ApplyConfigFile(*config, "x", &diagnostic).ok() ||
      !ApplyCommandLine(*config, args, &rest, &diagnostic).ok() ||
      !config->GetBool("b").ok() || !config->GetInteger("i").ok() ||
      !config->GetNumber("n").ok() || !config->GetString("s").ok() ||
      !config->OriginOf("s").ok() || !config->notices().empty() ||
      !WriteConfigJson(*config, ConfigRedaction::kRedact).ok() ||
      !RenderConfig(*config, ConfigRedaction::kReveal).ok() ||
      !RenderConfigHelp(schema).ok() ||
      ConfigRefusalName(ConfigRefusal::kNone).empty()) {
    return Status(ErrorCode::kInternal, "config");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
