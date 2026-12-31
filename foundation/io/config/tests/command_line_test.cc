// SPDX-License-Identifier: Apache-2.0
// Tests of command lines (config.h): the stated rules for "--KEY=VALUE",
// "--KEY VALUE", booleans, "--", "--help" and positional arguments; one
// test case per refusal with its argument and column; numbers to the last
// bit; transactions, origins and notices.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce {
namespace {

using config_test::Bits;
using config_test::ExpectedName;
using config_test::kSentinel;
using config_test::kSpecials;
using config_test::PreparedConfig;
using config_test::RandomSample;
using config_test::SampleConfig;
using config_test::Special;
using config_test::State;

Status Apply(Config& config, const std::vector<std::string>& arguments,
             CommandLineRest* rest, ConfigDiagnostic* diagnostic) {
  const std::vector<std::string_view> views(arguments.begin(), arguments.end());
  return ApplyCommandLine(config, views, rest, diagnostic);
}

TEST(ConfigCommandLine, AppliesBothFormsAndKeepsPositionals) {
  Config config = SampleConfig();
  CommandLineRest rest;
  ConfigDiagnostic diagnostic;
  diagnostic.refusal = ConfigRefusal::kSyntax;
  ASSERT_TRUE(
      Apply(config,
            {"input.dat", "--verbose", "--solver.tolerance=1e-3",
             "--mesh.offset", "-5", "--output.directory", "--x", "-",
             "--solver.method=gmres", "--mesh.size=-0.5", "--service.token="},
            &rest, &diagnostic)
          .ok());
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kNone);
  EXPECT_TRUE(*config.GetBool("verbose"));
  EXPECT_EQ(*config.GetNumber("solver.tolerance"), 1e-3);
  EXPECT_EQ(*config.GetInteger("mesh.offset"), -5);  // not an option
  EXPECT_EQ(*config.GetString("output.directory"), "--x");
  EXPECT_EQ(*config.GetString("solver.method"), "gmres");
  EXPECT_EQ(*config.GetNumber("mesh.size"), -0.5);
  EXPECT_EQ(*config.GetString("service.token"), "");
  EXPECT_EQ(rest.positional, (std::vector<std::string>{"input.dat", "-"}));
  EXPECT_FALSE(rest.help);
  // The origin is the option's argument, also when the value follows.
  EXPECT_EQ(config.OriginOf("mesh.offset")->source, ConfigSource::kCommandLine);
  EXPECT_EQ(config.OriginOf("mesh.offset")->argument, 3U);
  EXPECT_EQ(config.OriginOf("output.directory")->argument, 5U);
  EXPECT_EQ(config.OriginOf("solver.tolerance")->argument, 2U);
  EXPECT_EQ(config.OriginOf("solver.tolerance")->name, "");
}

TEST(ConfigCommandLine, BooleansTakeNoNextArgument) {
  Config config = SampleConfig();
  CommandLineRest rest;
  ASSERT_TRUE(Apply(config, {"--verbose", "false"}, &rest, nullptr).ok());
  EXPECT_TRUE(*config.GetBool("verbose"));
  EXPECT_EQ(rest.positional, (std::vector<std::string>{"false"}));
  Config other = SampleConfig();
  ASSERT_TRUE(Apply(other, {"--verbose=false"}, nullptr, nullptr).ok());
  EXPECT_FALSE(*other.GetBool("verbose"));
  EXPECT_EQ(other.OriginOf("verbose")->source, ConfigSource::kCommandLine);
  ASSERT_TRUE(Apply(other, {"--verbose=true"}, nullptr, nullptr).ok());
  EXPECT_TRUE(*other.GetBool("verbose"));
}

TEST(ConfigCommandLine, DoubleDashEndsOptions) {
  Config config = SampleConfig();
  CommandLineRest rest;
  ASSERT_TRUE(Apply(config, {"--verbose", "--", "--value=1", "-x", "--"}, &rest,
                    nullptr)
                  .ok());
  EXPECT_EQ(rest.positional,
            (std::vector<std::string>{"--value=1", "-x", "--"}));
  EXPECT_EQ(*config.GetNumber("value"), 0.0);
  // A value-taking option takes "--" as its value.
  ASSERT_TRUE(Apply(config, {"--output.directory", "--"}, &rest, nullptr).ok());
  EXPECT_EQ(*config.GetString("output.directory"), "--");
  EXPECT_TRUE(rest.positional.empty());
}

TEST(ConfigCommandLine, ReportsHelp) {
  Config config = SampleConfig();
  CommandLineRest rest;
  ASSERT_TRUE(Apply(config, {"--help", "--verbose"}, &rest, nullptr).ok());
  EXPECT_TRUE(rest.help);
  EXPECT_TRUE(*config.GetBool("verbose"));  // other options still apply.
  ASSERT_TRUE(Apply(config, {}, &rest, nullptr).ok());
  EXPECT_FALSE(rest.help);
}

struct RefusalCase {
  const char* name;
  std::vector<std::string> arguments;
  bool takes_rest;
  ConfigRefusal refusal;
  std::size_t argument;
  std::size_t column;
  std::string key;
};

std::vector<RefusalCase> ArgumentCases() {
  using R = ConfigRefusal;
  return {
      {"short option", {"--verbose", "-v"}, true, R::kShortOption, 1, 1, ""},
      {"negative number as an argument",
       {"-5"},
       true,
       R::kShortOption,
       0,
       1,
       ""},
      {"help with a value",
       {"--help=1"},
       true,
       R::kUnexpectedValue,
       0,
       3,
       "help"},
      {"help twice",
       {"--help", "--help"},
       true,
       R::kDuplicateKey,
       1,
       3,
       "help"},
      {"help not taken", {"--help"}, false, R::kUnexpectedValue, 0, 3, "help"},
      {"positional not taken",
       {"--verbose", "file"},
       false,
       R::kUnexpectedValue,
       1,
       1,
       ""},
  };
}

std::vector<RefusalCase> NameCases() {
  using R = ConfigRefusal;
  const std::string long_name(129, 'a');
  return {
      {"abbreviated option", {"--verb"}, true, R::kUnknownKey, 0, 3, "verb"},
      {"option in another case",
       {"--Verbose"},
       true,
       R::kUnknownKey,
       0,
       3,
       "Verbose"},
      {"section as an option",
       {"--solver=1"},
       true,
       R::kUnknownKey,
       0,
       3,
       "solver"},
      {"negated boolean",
       {"--no-verbose"},
       true,
       R::kUnknownKey,
       0,
       3,
       "no-verbose"},
      {"empty name", {"--=x"}, true, R::kUnknownKey, 0, 3, ""},
      {"option name too long",
       {"--" + long_name},
       true,
       R::kKeyTooLong,
       0,
       3,
       std::string(64, 'a')},
      {"repeated option, the same form",
       {"--value=1", "--value=2"},
       true,
       R::kDuplicateKey,
       1,
       3,
       "value"},
      {"repeated boolean, two forms",
       {"--verbose", "--verbose=false"},
       true,
       R::kDuplicateKey,
       1,
       3,
       "verbose"},
      {"repeated option, two forms",
       {"--value=1", "--value", "2"},
       true,
       R::kDuplicateKey,
       1,
       3,
       "value"},
  };
}

std::vector<RefusalCase> ValueCases() {
  using R = ConfigRefusal;
  return {
      {"missing value",
       {"--verbose", "--solver.tolerance"},
       true,
       R::kMissingValue,
       1,
       19,
       "solver.tolerance"},
      {"boolean given yes",
       {"--verbose=yes"},
       true,
       R::kWrongType,
       0,
       11,
       "verbose"},
      {"boolean given empty",
       {"--verbose="},
       true,
       R::kWrongType,
       0,
       11,
       "verbose"},
      {"integer given a fraction",
       {"--mesh.offset=1.5"},
       true,
       R::kWrongType,
       0,
       15,
       "mesh.offset"},
      {"integer given a plus sign",
       {"--mesh.offset", "+5"},
       true,
       R::kWrongType,
       1,
       1,
       "mesh.offset"},
      {"integer given white space",
       {"--mesh.offset= 5"},
       true,
       R::kWrongType,
       0,
       15,
       "mesh.offset"},
      {"number given text",
       {"--value=abc"},
       true,
       R::kWrongType,
       0,
       9,
       "value"},
      {"number given empty", {"--value="}, true, R::kWrongType, 0, 9, "value"},
      {"number with a comma",
       {"--value=1,5"},
       true,
       R::kWrongType,
       0,
       9,
       "value"},
      {"number given nan", {"--value=nan"}, true, R::kWrongType, 0, 9, "value"},
      {"number given inf", {"--value=inf"}, true, R::kWrongType, 0, 9, "value"},
      {"hexadecimal number",
       {"--value=0x10"},
       true,
       R::kWrongType,
       0,
       9,
       "value"},
  };
}

std::vector<RefusalCase> RangeCases() {
  using R = ConfigRefusal;
  return {
      {"integer overflow",
       {"--mesh.offset=9223372036854775808"},
       true,
       R::kIntegerOverflow,
       0,
       15,
       "mesh.offset"},
      {"number overflow",
       {"--value", "1e999"},
       true,
       R::kNumberRange,
       1,
       1,
       "value"},
      {"number underflow",
       {"--value=-1e-999"},
       true,
       R::kNumberRange,
       0,
       9,
       "value"},
      {"out of bounds",
       {"--mesh.offset=11"},
       true,
       R::kOutOfBounds,
       0,
       15,
       "mesh.offset"},
      {"not a choice",
       {"--solver.method=CG"},
       true,
       R::kNotAChoice,
       0,
       17,
       "solver.method"},
      {"string too long",
       {"--output.directory=" + std::string(257, 'x')},
       true,
       R::kStringTooLong,
       0,
       20,
       "output.directory"},
      {"invalid UTF-8",
       {"--verbose", "ab\xC3"},
       true,
       R::kInvalidUtf8,
       1,
       3,
       ""},
      {"4097 arguments", std::vector<std::string>(kMaxConfigArguments + 1, "p"),
       true, R::kTooLarge, kMaxConfigArguments, 1, ""},
      {"argument of 1 MiB + 1 bytes",
       {"--verbose", std::string(kMaxConfigBytes + 1, 'p')},
       true,
       R::kTooLarge,
       1,
       1,
       ""},
  };
}

std::vector<RefusalCase> RefusalCases() {
  std::vector<RefusalCase> all;
  for (RefusalCase& c : ArgumentCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : NameCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : ValueCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : RangeCases()) {
    all.push_back(std::move(c));
  }
  return all;
}

// Applies a refused command line to a prepared configuration and checks
// the status, the diagnostic, the whole message, the complete state and
// the caller's rest.
void ExpectRefused(const RefusalCase& c) {
  {
    Config config = PreparedConfig();
    const std::string before = State(config);
    CommandLineRest rest;
    rest.positional = {"kept"};
    rest.help = true;
    ConfigDiagnostic diagnostic;
    const Status status =
        Apply(config, c.arguments, c.takes_rest ? &rest : nullptr, &diagnostic);
    EXPECT_EQ(status.code(), ErrorCode::kConfiguration);
    EXPECT_EQ(diagnostic.refusal, c.refusal);
    EXPECT_EQ(diagnostic.argument, c.argument);
    EXPECT_EQ(diagnostic.column, c.column);
    EXPECT_EQ(diagnostic.line, 0U);
    EXPECT_EQ(diagnostic.key, c.key);
    // The whole message: the refusal, the position and the key; no value.
    std::string message = "configuration refused: ";
    message += ExpectedName(c.refusal);
    message += " in argument " + std::to_string(c.argument) + " column " +
               std::to_string(c.column);
    if (!c.key.empty()) {
      message += " key \"" + c.key + "\"";
    }
    EXPECT_EQ(status.message(), message);
    EXPECT_EQ(State(config), before);
    EXPECT_EQ(rest.positional, (std::vector<std::string>{"kept"}));
    EXPECT_TRUE(rest.help);
  }
}

TEST(ConfigCommandLine, RefusesEachDefectWithItsPosition) {
  for (const RefusalCase& c : RefusalCases()) {
    SCOPED_TRACE(c.name);
    ExpectRefused(c);
  }
}

TEST(ConfigCommandLine, AcceptsTheLargestCommandLines) {
  Config config = SampleConfig();
  CommandLineRest rest;
  const std::vector<std::string> many(kMaxConfigArguments, "p");
  EXPECT_TRUE(Apply(config, many, &rest, nullptr).ok());
  EXPECT_EQ(rest.positional.size(), kMaxConfigArguments);
  const std::string longest(kMaxConfigBytes, 'p');
  EXPECT_TRUE(Apply(config, {"--verbose", longest}, &rest, nullptr).ok());
  EXPECT_EQ(rest.positional, (std::vector<std::string>{longest}));
}

// The encoding of every argument is checked before the options are read:
// an invalid argument after a short option is reported first.
TEST(ConfigCommandLine, ChecksEncodingBeforeOptions) {
  ExpectRefused({"short option, then invalid UTF-8",
                 {"-v", "\xFF"},
                 true,
                 ConfigRefusal::kInvalidUtf8,
                 1,
                 1,
                 ""});
}

TEST(ConfigCommandLine, RefusedCommandLineChangesNothing) {
  Config config = SampleConfig();
  ASSERT_TRUE(Apply(config, {"--value=2"}, nullptr, nullptr).ok());
  const std::string before = State(config);
  ConfigDiagnostic diagnostic;
  EXPECT_FALSE(Apply(config,
                     {"--verbose", "--solver.restart=4", "--service.token",
                      "hunter2", "--mesh.offset=99"},
                     nullptr, &diagnostic)
                   .ok());
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kOutOfBounds);
  EXPECT_EQ(State(config), before);
  EXPECT_TRUE(config.notices().empty());
}

TEST(ConfigCommandLine, MessagesHoldNoValue) {
  Config config = SampleConfig();
  ConfigDiagnostic diagnostic;
  Status status = Apply(config, {"--service.token=hunter2", "--verbose=no"},
                        nullptr, &diagnostic);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kWrongType);
  EXPECT_EQ(status.message().find("hunter2"), std::string_view::npos);
  EXPECT_EQ(status.message().find("no\""), std::string_view::npos);
  status = Apply(config, {"--service.token=" + std::string(65, 'Z')}, nullptr,
                 &diagnostic);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kStringTooLong);
  EXPECT_EQ(status.message().find("ZZ"), std::string_view::npos);
  // An unknown option's value is not part of its key.
  status = Apply(config, {"--token=hunter2"}, nullptr, &diagnostic);
  EXPECT_EQ(diagnostic.key, "token");
  EXPECT_EQ(status.message().find("hunter2"), std::string_view::npos);
}

TEST(ConfigCommandLine, RecordsDeprecatedKeys) {
  Config config = SampleConfig();
  CommandLineRest rest;
  ASSERT_TRUE(
      Apply(config, {"x", "--solver.restart", "8"}, &rest, nullptr).ok());
  EXPECT_EQ(*config.GetInteger("solver.restart"), 8);
  ASSERT_EQ(config.notices().size(), 1U);
  EXPECT_EQ(config.notices()[0].key, "solver.restart");
  EXPECT_EQ(config.notices()[0].note, "use solver.gmres.restart");
  EXPECT_EQ(config.notices()[0].origin.source, ConfigSource::kCommandLine);
  EXPECT_EQ(config.notices()[0].origin.argument, 1U);
}

TEST(ConfigCommandLine, LaterCommandLineReplacesEarlier) {
  Config config = SampleConfig();
  ASSERT_TRUE(Apply(config, {"--value=1"}, nullptr, nullptr).ok());
  ASSERT_TRUE(Apply(config, {"--verbose", "--value=5"}, nullptr, nullptr).ok());
  EXPECT_EQ(*config.GetNumber("value"), 5.0);
  EXPECT_EQ(config.OriginOf("value")->argument, 1U);
}

// Numbers: the specials of config_test_support.h and the shared random
// sample, each read from a value set to kSentinel.
TEST(ConfigCommandLine, ReadsNumbersToTheLastBit) {
  const auto read = [](const std::string& text) {
    Config config = SampleConfig();
    EXPECT_TRUE(Apply(config, {"--value=7.5"}, nullptr, nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), kSentinel);
    EXPECT_TRUE(
        Apply(config, {"--verbose", "--value", text}, nullptr, nullptr).ok());
    EXPECT_EQ(config.OriginOf("value")->argument, 1U);
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kCommandLine);
    return Bits(*config.GetNumber("value"));
  };
  for (const Special& s : kSpecials) {
    SCOPED_TRACE(s.text);
    EXPECT_EQ(read(s.text), s.bits);
  }
  for (const auto& [text, bits] : RandomSample()) {
    SCOPED_TRACE(text);
    ASSERT_EQ(read(text), bits);
  }
  // The integer token -0 is the integer 0.
  Config config = SampleConfig();
  ASSERT_TRUE(Apply(config, {"--mesh.offset=3"}, nullptr, nullptr).ok());
  ASSERT_EQ(*config.GetInteger("mesh.offset"), 3);
  ASSERT_TRUE(Apply(config, {"--mesh.offset=-0"}, nullptr, nullptr).ok());
  EXPECT_EQ(*config.GetInteger("mesh.offset"), 0);
}

}  // namespace
}  // namespace imce
