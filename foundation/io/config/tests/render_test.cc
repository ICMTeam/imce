// SPDX-License-Identifier: Apache-2.0
// Tests of rendering (config.h): canonical JSON with sensitive values
// redacted, read back to the same values when revealed; the listing with
// origins; and the help, written out by hand from the documented format.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "config_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce {
namespace {

using config_test::SampleConfig;

constexpr std::string_view kDefaultsRedacted =
    R"({"mesh":{"offset":0,"size":0.5},"output":{"directory":"out"},)"
    R"("service":{"token":"<redacted>"},"solver":{"max_iterations":100,)"
    R"("method":"cg","restart":30,"tolerance":1e-08},"value":0.0,)"
    R"("verbose":false})";

TEST(ConfigRender, WritesCanonicalJsonWithRedaction) {
  Config config = SampleConfig();
  EXPECT_EQ(*WriteConfigJson(config, ConfigRedaction::kRedact),
            kDefaultsRedacted);
  ASSERT_TRUE(ApplyConfigText(config, R"({"service":{"token":"hunter2"}})", "t",
                              nullptr)
                  .ok());
  EXPECT_EQ(*WriteConfigJson(config, ConfigRedaction::kRedact),
            kDefaultsRedacted);
  const std::string revealed =
      *WriteConfigJson(config, ConfigRedaction::kReveal);
  EXPECT_NE(revealed.find(R"("token":"hunter2")"), std::string::npos);
  EXPECT_EQ(revealed.find("<redacted>"), std::string::npos);
}

TEST(ConfigRender, RevealedJsonReadsBackToTheSameValues) {
  Config config = SampleConfig();
  ASSERT_TRUE(
      ApplyConfigText(
          config,
          R"({"verbose":true,"solver":{"tolerance":-0.0,"method":"bicgstab",)"
          R"("max_iterations":1000000,"restart":2},"value":4.9e-324,)"
          R"("output":{"directory":"a\"b\\c\n\u0001\u00e9\ud83d\ude00"},)"
          R"("service":{"token":"s3cr3t"},"mesh":{"offset":-10,"size":-1}})",
          "t", nullptr)
          .ok());
  const std::string written =
      *WriteConfigJson(config, ConfigRedaction::kReveal);
  Config copy = SampleConfig();
  ASSERT_TRUE(ApplyConfigText(copy, written, "copy", nullptr).ok());
  EXPECT_EQ(*WriteConfigJson(copy, ConfigRedaction::kReveal), written);
  EXPECT_TRUE(*copy.GetBool("verbose"));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*copy.GetNumber("solver.tolerance")),
            UINT64_C(0x8000000000000000));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*copy.GetNumber("value")), 1U);
  EXPECT_EQ(*copy.GetString("output.directory"),
            "a\"b\\c\n\x01\xC3\xA9\xF0\x9F\x98\x80");
  EXPECT_EQ(*copy.GetString("service.token"), "s3cr3t");
  EXPECT_EQ(*copy.GetInteger("mesh.offset"), -10);
  EXPECT_EQ(*copy.GetString("solver.method"), "bicgstab");

  // Random finite doubles: written, read back, the same 64 bits.
  std::mt19937_64 engine(1231);
  for (int i = 0; i < 20000; ++i) {
    const double x = std::bit_cast<double>(engine());
    if (!std::isfinite(x)) {
      continue;
    }
    Config a = SampleConfig();
    // Set the value exactly through a text written with 17 digits.
    char text[64];
    std::snprintf(text, sizeof text, "{\"value\":%.17g}", x);
    ASSERT_TRUE(ApplyConfigText(a, text, "t", nullptr).ok()) << text;
    const std::string json = *WriteConfigJson(a, ConfigRedaction::kReveal);
    Config b = SampleConfig();
    ASSERT_TRUE(ApplyConfigText(b, json, "t", nullptr).ok()) << json;
    ASSERT_EQ(std::bit_cast<std::uint64_t>(*b.GetNumber("value")),
              std::bit_cast<std::uint64_t>(x))
        << json;
  }
}

TEST(ConfigRender, ListsValuesWithOrigins) {
  Config config = SampleConfig();
  EXPECT_EQ(*RenderConfig(config, ConfigRedaction::kRedact),
            "mesh.offset = 0 (default)\n"
            "mesh.size = 0.5 (default)\n"
            "output.directory = \"out\" (default)\n"
            "service.token = <redacted> (default)\n"
            "solver.max_iterations = 100 (default)\n"
            "solver.method = \"cg\" (default)\n"
            "solver.restart = 30 (default)\n"
            "solver.tolerance = 1e-08 (default)\n"
            "value = 0.0 (default)\n"
            "verbose = false (default)\n");
  ASSERT_TRUE(ApplyConfigText(
                  config, "{\"service\":{\"token\":\"hunter2\"},\n\"value\":2}",
                  "run \"a\".json", nullptr)
                  .ok());
  const std::string_view args[] = {"in", "--verbose"};
  CommandLineRest rest;
  ASSERT_TRUE(ApplyCommandLine(config, args, &rest, nullptr).ok());
  const std::string redacted = *RenderConfig(config, ConfigRedaction::kRedact);
  EXPECT_NE(redacted.find("service.token = <redacted> (text \"run \\\"a\\\""
                          ".json\" line 1 column 13)\n"),
            std::string::npos)
      << redacted;
  EXPECT_NE(redacted.find(
                "value = 2.0 (text \"run \\\"a\\\".json\" line 2 column 1)\n"),
            std::string::npos)
      << redacted;
  EXPECT_NE(redacted.find("verbose = true (command line argument 1)\n"),
            std::string::npos)
      << redacted;
  EXPECT_EQ(redacted.find("hunter2"), std::string::npos);
  const std::string revealed = *RenderConfig(config, ConfigRedaction::kReveal);
  EXPECT_NE(revealed.find("service.token = \"hunter2\" (text"),
            std::string::npos)
      << revealed;
}

TEST(ConfigRender, WritesHelpFromTheSchema) {
  ConfigSchema schema;
  const std::array<std::string_view, 2> choices = {"one", "two"};
  ASSERT_TRUE(schema.AddBool("b", true, "A flag.").ok());
  ASSERT_TRUE(schema
                  .AddInteger("a.z", 3, -5, 7, "An integer.",
                              {.deprecation = "use a.y"})
                  .ok());
  ASSERT_TRUE(schema.AddNumber("a_b", 0.25, -1.5, 1e300, "A number.").ok());
  ASSERT_TRUE(schema.AddString("s", "x\"y", 8, "A string.").ok());
  ASSERT_TRUE(schema
                  .AddString("k", "pw", 16, "A key.",
                             {.sensitive = true, .deprecation = {}})
                  .ok());
  ASSERT_TRUE(schema.AddChoice("c", "two", choices, "A choice.").ok());
  EXPECT_EQ(*RenderConfigHelp(schema),
            "Options:\n"
            "  --help\n"
            "      Show this help.\n"
            "  --a.z=<integer>\n"
            "      An integer.\n"
            "      integer in [-5, 7]; default 3\n"
            "      deprecated: use a.y\n"
            "  --a_b=<number>\n"
            "      A number.\n"
            "      number in [-1.5, 1e+300]; default 0.25\n"
            "  --b[=true|false]\n"
            "      A flag.\n"
            "      boolean; default true\n"
            "  --c=<choice>\n"
            "      A choice.\n"
            "      one of one, two; default \"two\"\n"
            "  --k=<string>\n"
            "      A key.\n"
            "      string of at most 16 bytes; default hidden\n"
            "  --s=<string>\n"
            "      A string.\n"
            "      string of at most 8 bytes; default \"x\\\"y\"\n");
}

// Every key of the sample schema has one option line, in byte order, and
// each option the help names is accepted by the command line.
TEST(ConfigRender, HelpNamesEveryKeyOnce) {
  const ConfigSchema schema = config_test::SampleSchema();
  const std::string help = *RenderConfigHelp(schema);
  const std::vector<std::string> keys = {"mesh.offset",
                                         "mesh.size",
                                         "output.directory",
                                         "service.token",
                                         "solver.max_iterations",
                                         "solver.method",
                                         "solver.restart",
                                         "solver.tolerance",
                                         "value",
                                         "verbose"};
  std::vector<std::string> listed;
  std::size_t at = 0;
  while ((at = help.find("\n  --", at)) != std::string::npos) {
    at += 5;
    const std::size_t end = help.find_first_of("=[\n", at);
    listed.push_back(help.substr(at, end - at));
  }
  ASSERT_FALSE(listed.empty());
  EXPECT_EQ(listed.front(), "help");
  listed.erase(listed.begin());
  EXPECT_EQ(listed, keys);
  for (const std::string& key : keys) {
    Config config = SampleConfig();
    const std::string option = "--" + key;
    const std::string_view args[] = {option, "1"};
    ConfigDiagnostic diagnostic;
    (void)ApplyCommandLine(config, args, nullptr, &diagnostic);
    EXPECT_NE(diagnostic.refusal, ConfigRefusal::kUnknownKey) << key;
  }
  EXPECT_NE(help.find("one of cg, gmres, bicgstab; default \"cg\""),
            std::string::npos);
  EXPECT_NE(help.find("deprecated: use solver.gmres.restart"),
            std::string::npos);
  EXPECT_NE(help.find("string of at most 64 bytes; default hidden"),
            std::string::npos);
}

}  // namespace
}  // namespace imce
