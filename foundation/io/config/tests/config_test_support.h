// SPDX-License-Identifier: Apache-2.0
// Shared fixtures of the foundation.io config tests: a sample schema and
// the complete state of a configuration as text.
#ifndef IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <array>
#include <cfloat>
#include <string>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce::config_test {

inline constexpr std::array<std::string_view, 3> kMethods = {"cg", "gmres",
                                                             "bicgstab"};

// The sample schema of the tests:
//   mesh.offset             integer in [-10, 10], default 0
//   mesh.size               number in [-1, 1], default 0.5
//   output.directory        string of at most 256 bytes, default "out"
//   service.token           sensitive string of at most 64 bytes, default ""
//   solver.max_iterations   integer in [1, 1000000], default 100
//   solver.method           choice of cg, gmres, bicgstab, default "cg"
//   solver.restart          deprecated integer in [1, 1000], default 30
//   solver.tolerance        number in [0, 1], default 1e-8
//   value                   number in [-DBL_MAX, DBL_MAX], default 0
//   verbose                 boolean, default false
inline ConfigSchema SampleSchema() {
  ConfigSchema schema;
  EXPECT_TRUE(schema.AddBool("verbose", false, "Print progress.").ok());
  EXPECT_TRUE(schema
                  .AddInteger("solver.max_iterations", 100, 1, 1000000,
                              "Iteration limit.")
                  .ok());
  EXPECT_TRUE(
      schema.AddNumber("solver.tolerance", 1e-8, 0.0, 1.0, "Tolerance.").ok());
  EXPECT_TRUE(
      schema.AddChoice("solver.method", "cg", kMethods, "Krylov method.").ok());
  EXPECT_TRUE(schema
                  .AddInteger("solver.restart", 30, 1, 1000, "GMRES restart.",
                              {.deprecation = "use solver.gmres.restart"})
                  .ok());
  EXPECT_TRUE(
      schema.AddString("output.directory", "out", 256, "Output directory.")
          .ok());
  EXPECT_TRUE(schema
                  .AddString("service.token", "", 64, "Access token.",
                             {.sensitive = true, .deprecation = {}})
                  .ok());
  EXPECT_TRUE(
      schema.AddInteger("mesh.offset", 0, -10, 10, "Index offset.").ok());
  EXPECT_TRUE(schema.AddNumber("mesh.size", 0.5, -1.0, 1.0, "Cell size.").ok());
  EXPECT_TRUE(
      schema.AddNumber("value", 0.0, -DBL_MAX, DBL_MAX, "Any number.").ok());
  return schema;
}

inline Config SampleConfig() {
  Result<Config> config = MakeConfig(SampleSchema());
  EXPECT_TRUE(config.ok());
  return std::move(*config);
}

// Every value with its origin, sensitive values revealed, and every
// notice: the complete state of a configuration.
inline std::string State(const Config& config) {
  Result<std::string> text = RenderConfig(config, ConfigRedaction::kReveal);
  EXPECT_TRUE(text.ok());
  std::string state = text.ok() ? *text : std::string("<failed>");
  for (const ConfigNotice& notice : config.notices()) {
    state += "notice " + notice.key + " " + notice.note + " " +
             std::to_string(static_cast<int>(notice.origin.source)) + " " +
             notice.origin.name + " " + std::to_string(notice.origin.line) +
             ":" + std::to_string(notice.origin.column) + " " +
             std::to_string(notice.origin.argument) + "\n";
  }
  return state;
}

}  // namespace imce::config_test

#endif  // IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_
