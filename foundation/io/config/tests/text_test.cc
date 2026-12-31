// SPDX-License-Identifier: Apache-2.0
// Tests of configuration text (config.h): the accepted grammar, one test
// case per refusal with its line and column, numbers read to the last bit
// in any locale, transactions, precedence, origins, deprecation notices and
// files.
#include <gtest/gtest.h>
#include <locale.h>  // NOLINT(modernize-deprecated-headers): newlocale.

#include <bit>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <random>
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

constexpr std::string_view kSample = R"({
  "verbose": true,
  "solver": {
    "max_iterations": 250,
    "tolerance": 1e-10,
    "method": "gmres"
  },
  "output": {"directory": "r\u00e9sultats"},
  "service": {"token": "hunter2"},
  "mesh": {"offset": -3, "size": -0.25},
  "value": 6.02214076e23
})";

TEST(ConfigText, AppliesEveryTypeWithOrigins) {
  Config config = SampleConfig();
  ConfigDiagnostic diagnostic;
  diagnostic.refusal = ConfigRefusal::kSyntax;
  ASSERT_TRUE(ApplyConfigText(config, kSample, "case.json", &diagnostic).ok());
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kNone);
  EXPECT_TRUE(*config.GetBool("verbose"));
  EXPECT_EQ(*config.GetInteger("solver.max_iterations"), 250);
  EXPECT_EQ(*config.GetNumber("solver.tolerance"), 1e-10);
  EXPECT_EQ(*config.GetString("solver.method"), "gmres");
  EXPECT_EQ(*config.GetString("output.directory"), "r\xC3\xA9sultats");
  EXPECT_EQ(*config.GetString("service.token"), "hunter2");
  EXPECT_EQ(*config.GetInteger("mesh.offset"), -3);
  EXPECT_EQ(*config.GetNumber("mesh.size"), -0.25);
  EXPECT_EQ(*config.GetNumber("value"), 6.02214076e23);
  // Untouched keys keep their defaults.
  EXPECT_EQ(*config.GetInteger("solver.restart"), 30);

  // The origin is the member's key: line and column of its quotation mark.
  const Result<ConfigOrigin> tolerance = config.OriginOf("solver.tolerance");
  ASSERT_TRUE(tolerance.ok());
  EXPECT_EQ(tolerance->source, ConfigSource::kText);
  EXPECT_EQ(tolerance->name, "case.json");
  EXPECT_EQ(tolerance->line, 5U);
  EXPECT_EQ(tolerance->column, 5U);
  const Result<ConfigOrigin> size = config.OriginOf("mesh.size");
  EXPECT_EQ(size->line, 10U);
  EXPECT_EQ(size->column, 26U);
  const Result<ConfigOrigin> restart = config.OriginOf("solver.restart");
  EXPECT_EQ(restart->source, ConfigSource::kDefault);
  EXPECT_EQ(restart->name, "");
  EXPECT_EQ(restart->line, 0U);
  EXPECT_TRUE(config.notices().empty());
}

TEST(ConfigText, AcceptsWhiteSpaceEscapesAndEmptyObjects) {
  Config config = SampleConfig();
  const std::string before = State(config);
  ASSERT_TRUE(ApplyConfigText(config, " \t\r\n{ } \r\n", "a", nullptr).ok());
  ASSERT_TRUE(ApplyConfigText(config, R"({"solver":{}})", "a", nullptr).ok());
  EXPECT_EQ(State(config), before);  // nothing named, nothing changed.

  // Every escape of the grammar; a key written with an escape.
  ASSERT_TRUE(
      ApplyConfigText(
          config,
          "{\"output\":{\"directory\":"
          R"("\"\\\/\b\f\n\r\t\u0041\u00e9\u20ac\ud83d\ude00\uD834\uDD1E"},)"
          "\r\n\t\"\\u0076erbose\"\t:\ttrue}",
          "a", nullptr)
          .ok());
  EXPECT_EQ(*config.GetString("output.directory"),
            "\"\\/\b\f\n\r\tA\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"
            "\xF0\x9D\x84\x9E");
  EXPECT_TRUE(*config.GetBool("verbose"));
  EXPECT_EQ(config.OriginOf("verbose")->line, 2U);
  EXPECT_EQ(config.OriginOf("verbose")->column, 2U);
}

// One input defect per case; the refusal, its position and the key; the
// configuration is unchanged.
struct RefusalCase {
  const char* name;
  std::string text;
  ConfigRefusal refusal;
  std::size_t line;
  std::size_t column;
  std::string key;
};

std::vector<RefusalCase> GrammarCases() {
  using R = ConfigRefusal;
  return {
      {"empty text", "", R::kSyntax, 1, 1, ""},
      {"not an object", "true", R::kSyntax, 1, 1, ""},
      {"array at the top", "[]", R::kSyntax, 1, 1, ""},
      {"byte order mark", "\xEF\xBB\xBF{}", R::kSyntax, 1, 1, ""},
      {"comment", "{/*c*/}", R::kSyntax, 1, 2, ""},
      {"trailing comma", R"({"verbose":true,})", R::kSyntax, 1, 17, ""},
      {"missing colon", R"({"verbose" true})", R::kSyntax, 1, 12, ""},
      {"missing comma", R"({"verbose":true "value":1})", R::kSyntax, 1, 17, ""},
      {"single quotes", "{'verbose':true}", R::kSyntax, 1, 2, ""},
      {"no fraction digits", R"({"value":1.})", R::kSyntax, 1, 12, "value"},
      {"no exponent digits", R"({"value":1e})", R::kSyntax, 1, 12, "value"},
      {"leading zero", R"({"value":01})", R::kSyntax, 1, 11, ""},
      {"plus sign", R"({"value":+1})", R::kSyntax, 1, 10, "value"},
      {"leading point", R"({"value":.5})", R::kSyntax, 1, 10, "value"},
      {"NaN", R"({"value":NaN})", R::kSyntax, 1, 10, "value"},
      {"Infinity", R"({"value":Infinity})", R::kSyntax, 1, 10, "value"},
      {"capital True", R"({"verbose":True})", R::kSyntax, 1, 12, "verbose"},
  };
}

std::vector<RefusalCase> StringCases() {
  using R = ConfigRefusal;
  return {
      {"raw tab in a string", "{\"output\":{\"directory\":\"a\tb\"}}",
       R::kSyntax, 1, 26, "output.directory"},
      {"unterminated at the end", R"({"output":{"directory":"abc)",
       R::kUnterminatedString, 1, 24, "output.directory"},
      {"unterminated at a line feed", "{\"output\":{\"directory\":\"ab\n\"}}",
       R::kUnterminatedString, 1, 24, "output.directory"},
      {"unterminated key", R"({"verb)", R::kUnterminatedString, 1, 2, ""},
      {"unknown escape", R"({"output":{"directory":"a\x"}})", R::kInvalidEscape,
       1, 26, "output.directory"},
      {"lone high surrogate", R"({"output":{"directory":"\ud800"}})",
       R::kInvalidEscape, 1, 25, "output.directory"},
      {"high surrogate and no low",
       R"({"output":{"directory":"\ud800\u0041"}})", R::kInvalidEscape, 1, 25,
       "output.directory"},
      {"lone low surrogate", R"({"output":{"directory":"\udc00"}})",
       R::kInvalidEscape, 1, 25, "output.directory"},
      {"bad hexadecimal digit", R"({"output":{"directory":"\u12g4"}})",
       R::kInvalidEscape, 1, 25, "output.directory"},
      {"text after the object", "{} x", R::kTrailingContent, 1, 4, ""},
      {"second object", "{}{}", R::kTrailingContent, 1, 3, ""},
      {"null", R"({"verbose":null})", R::kUnsupportedValue, 1, 12, "verbose"},
      {"array", R"({"verbose":[true]})", R::kUnsupportedValue, 1, 12,
       "verbose"},
      {"array for a section", R"({"solver":[]})", R::kUnsupportedValue, 1, 11,
       ""},
  };
}

std::vector<RefusalCase> KeyCases() {
  using R = ConfigRefusal;
  const std::string a128(128, 'a');
  const std::string a129(129, 'a');
  return {
      {"key too long", "{\"" + a129 + "\":1}", R::kKeyTooLong, 1, 2,
       std::string(64, 'a')},
      {"nested key too long",
       R"({"solver":{")" + std::string(122, 'b') + R"(":1}})", R::kKeyTooLong,
       1, 12, "solver." + std::string(57, 'b')},
      {"longest nested key, unknown",
       R"({"solver":{")" + std::string(121, 'b') + R"(":1}})", R::kUnknownKey,
       1, 12, "solver." + std::string(57, 'b')},
      {"longest key, unknown", "{\"" + a128 + "\":1}", R::kUnknownKey, 1, 2,
       std::string(64, 'a')},
      {"abbreviated key", R"({"verbos":true})", R::kUnknownKey, 1, 2, "verbos"},
      {"key in another case", R"({"Verbose":true})", R::kUnknownKey, 1, 2,
       "Verbose"},
      {"dotted member", R"({"solver.tolerance":1})", R::kUnknownKey, 1, 2,
       "solver.tolerance"},
      {"unknown nested key", R"({"solver":{"tol":1}})", R::kUnknownKey, 1, 12,
       "solver.tol"},
      {"unknown key after a section", R"({"mesh":{"size":0.5},"x":1})",
       R::kUnknownKey, 1, 22, "x"},
      {"repeated key", R"({"verbose":true,"verbose":false})", R::kDuplicateKey,
       1, 17, "verbose"},
      {"repeated key through an escape",
       R"({"verbose":true,"\u0076erbose":true})", R::kDuplicateKey, 1, 17,
       "verbose"},
      {"repeated section", R"({"solver":{},"solver":{}})", R::kDuplicateKey, 1,
       14, "solver"},
      {"boolean given 1", R"({"verbose":1})", R::kWrongType, 1, 12, "verbose"},
      {"boolean given a string", R"({"verbose":"true"})", R::kWrongType, 1, 12,
       "verbose"},
  };
}

std::vector<RefusalCase> ValueCases() {
  using R = ConfigRefusal;
  return {
      {"integer given a fraction", R"({"mesh":{"offset":1.5}})", R::kWrongType,
       1, 19, "mesh.offset"},
      {"integer given an exponent", R"({"mesh":{"offset":1e0}})", R::kWrongType,
       1, 19, "mesh.offset"},
      {"integer given a string", R"({"mesh":{"offset":"1"}})", R::kWrongType, 1,
       19, "mesh.offset"},
      {"number given a string", R"({"value":"1"})", R::kWrongType, 1, 10,
       "value"},
      {"number given a boolean", R"({"value":true})", R::kWrongType, 1, 10,
       "value"},
      {"string given a number", R"({"output":{"directory":5}})", R::kWrongType,
       1, 24, "output.directory"},
      {"choice given a boolean", R"({"solver":{"method":true}})", R::kWrongType,
       1, 21, "solver.method"},
      {"section given a number", R"({"solver":1})", R::kWrongType, 1, 11, ""},
      {"key given an object", R"({"verbose":{}})", R::kWrongType, 1, 12,
       "verbose"},
      {"integer above 2^63 - 1", R"({"mesh":{"offset":9223372036854775808}})",
       R::kIntegerOverflow, 1, 19, "mesh.offset"},
      {"integer below -2^63", R"({"mesh":{"offset":-9223372036854775809}})",
       R::kIntegerOverflow, 1, 19, "mesh.offset"},
      {"2^63 - 1 out of bounds", R"({"mesh":{"offset":9223372036854775807}})",
       R::kOutOfBounds, 1, 19, "mesh.offset"},
      {"number overflows", R"({"value":1e309})", R::kNumberRange, 1, 10,
       "value"},
      {"negative number overflows", R"({"value":-1.8e308})", R::kNumberRange, 1,
       10, "value"},
      {"number underflows to zero", R"({"value":1e-400})", R::kNumberRange, 1,
       10, "value"},
      {"just below half the least subnormal",
       R"({"value":2.4703282292062327e-324})", R::kNumberRange, 1, 10, "value"},
      {"number above the bound", R"({"solver":{"tolerance":1.5}})",
       R::kOutOfBounds, 1, 24, "solver.tolerance"},
      {"number below the bound", R"({"solver":{"tolerance":-0.1}})",
       R::kOutOfBounds, 1, 24, "solver.tolerance"},
      {"integer below the bound", R"({"solver":{"max_iterations":0}})",
       R::kOutOfBounds, 1, 29, "solver.max_iterations"},
      {"choice in another case", R"({"solver":{"method":"CG"}})",
       R::kNotAChoice, 1, 21, "solver.method"},
      {"empty choice", R"({"solver":{"method":""}})", R::kNotAChoice, 1, 21,
       "solver.method"},
  };
}

std::vector<RefusalCase> EncodingCases() {
  using R = ConfigRefusal;
  std::string e128;
  for (int i = 0; i < 128; ++i) {
    e128 += "\\u00e9";  // 2 bytes each: 256 bytes, the largest length.
  }
  return {
      {"text of 1 MiB + 1 bytes", "{}" + std::string(kMaxConfigBytes - 1, ' '),
       R::kTooLarge, 1, 1, ""},
      {"string one byte too long",
       R"({"output":{"directory":")" + std::string(257, 'x') + R"("}})",
       R::kStringTooLong, 1, 24, "output.directory"},
      {"escaped string one byte too long",
       R"({"output":{"directory":")" + e128 + R"(x"}})", R::kStringTooLong, 1,
       24, "output.directory"},
      {"overlong UTF-8", "{\"output\":{\"directory\":\"\xC0\xAF\"}}",
       R::kInvalidUtf8, 1, 25, ""},
      {"UTF-8 surrogate", "{\"output\":{\"directory\":\"\xED\xA0\x80\"}}",
       R::kInvalidUtf8, 1, 25, ""},
      {"UTF-8 above U+10FFFF",
       "{\"output\":{\"directory\":\"\xF4\x90\x80\x80\"}}", R::kInvalidUtf8, 1,
       25, ""},
      {"lone continuation byte", "{\"output\":{\"directory\":\"\x80\"}}",
       R::kInvalidUtf8, 1, 25, ""},
      {"truncated UTF-8", "{\"output\":{\"directory\":\"\xE2\x82\"}}",
       R::kInvalidUtf8, 1, 25, ""},
      {"invalid byte outside strings", "{\n\xFF}", R::kInvalidUtf8, 2, 1, ""},
      {"position on a later line",
       "{\n  \"verbose\": true,\n  \"solver\": {\n    \"tolerance\": 2\n  }\n}",
       R::kOutOfBounds, 4, 18, "solver.tolerance"},
      {"position after CR LF", "{\r\n  \"value\": x\r\n}", R::kSyntax, 2, 12,
       "value"},
  };
}

std::vector<RefusalCase> RefusalCases() {
  std::vector<RefusalCase> all;
  for (RefusalCase& c : GrammarCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : StringCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : KeyCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : ValueCases()) {
    all.push_back(std::move(c));
  }
  for (RefusalCase& c : EncodingCases()) {
    all.push_back(std::move(c));
  }
  return all;
}

TEST(ConfigText, RefusesEachDefectWithItsPosition) {
  for (const RefusalCase& c : RefusalCases()) {
    SCOPED_TRACE(c.name);
    Config config = PreparedConfig();
    const std::string before = State(config);
    ConfigDiagnostic diagnostic;
    const Status status =
        ApplyConfigText(config, c.text, "in.json", &diagnostic);
    EXPECT_EQ(status.code(), ErrorCode::kConfiguration);
    EXPECT_EQ(diagnostic.refusal, c.refusal);
    EXPECT_EQ(diagnostic.line, c.line);
    EXPECT_EQ(diagnostic.column, c.column);
    EXPECT_EQ(diagnostic.key, c.key);
    // The whole message: the refusal, the source, the position and the
    // key; no value.
    std::string message = "configuration refused: ";
    message += ExpectedName(c.refusal);
    message += " in text \"in.json\" line " + std::to_string(c.line) +
               " column " + std::to_string(c.column);
    if (!c.key.empty()) {
      message += " key \"" + c.key + "\"";
    }
    EXPECT_EQ(status.message(), message);
    EXPECT_EQ(State(config), before);
  }
}

TEST(ConfigText, AcceptsTheBoundaryOfEachRefusal) {
  std::string e128;
  for (int i = 0; i < 128; ++i) {
    e128 += "\\u00e9";
  }
  Config config = SampleConfig();
  // 256 bytes after decoding: the largest length.
  ASSERT_TRUE(ApplyConfigText(config,
                              "{\"output\":{\"directory\":\"" + e128 + "\"}}",
                              "a", nullptr)
                  .ok());
  EXPECT_EQ(config.GetString("output.directory")->size(), 256U);
  ASSERT_TRUE(ApplyConfigText(
                  config,
                  R"({"mesh":{"offset":-10,"size":1},"solver":{"tolerance":0,)"
                  R"("max_iterations":1000000,"method":"bicgstab"}})",
                  "a", nullptr)
                  .ok());
  EXPECT_EQ(*config.GetInteger("mesh.offset"), -10);
  EXPECT_EQ(*config.GetNumber("mesh.size"), 1.0);
  EXPECT_EQ(*config.GetInteger("solver.max_iterations"), 1000000);
  // -0.0 lies in [0, 1] and keeps its sign.
  ASSERT_TRUE(
      ApplyConfigText(config, R"({"solver":{"tolerance":-0.0}})", "a", nullptr)
          .ok());
  EXPECT_TRUE(std::signbit(*config.GetNumber("solver.tolerance")));
  // Zero digits with a huge exponent are zero, not an underflow.
  ASSERT_TRUE(ApplyConfigText(config, R"({"value":5})", "a", nullptr).ok());
  ASSERT_EQ(*config.GetNumber("value"), 5.0);
  ASSERT_TRUE(
      ApplyConfigText(config, R"({"value":0e-99999})", "a", nullptr).ok());
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*config.GetNumber("value")), 0U);
  // A text of exactly kMaxConfigBytes bytes.
  std::string large = "{}";
  large.resize(kMaxConfigBytes, ' ');
  EXPECT_TRUE(ApplyConfigText(config, large, "a", nullptr).ok());
}

TEST(ConfigText, MessagesHoldNoValue) {
  Config config = SampleConfig();
  ConfigDiagnostic diagnostic;
  Status status =
      ApplyConfigText(config, R"({"service":{"token":"hunter2"},"verbose":1})",
                      "a", &diagnostic);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kWrongType);
  EXPECT_EQ(status.message().find("hunter2"), std::string_view::npos);
  const std::string secret(65, 'Z');
  status = ApplyConfigText(config, R"({"service":{"token":")" + secret + "\"}}",
                           "a", &diagnostic);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kStringTooLong);
  EXPECT_EQ(status.message().find("ZZ"), std::string_view::npos);
  EXPECT_EQ(diagnostic.key, "service.token");
  // A long unknown key is cut to kMaxConfigExcerptBytes bytes at a
  // character boundary.
  std::string key = "z";
  for (int i = 0; i < 40; ++i) {
    key += "\xC3\xA9";  // 2 bytes each
  }
  status = ApplyConfigText(config, "{\"" + key + "\":1}", "a", &diagnostic);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kUnknownKey);
  EXPECT_EQ(diagnostic.key, key.substr(0, 63));
}

// Numbers: the specials of config_test_support.h with their bits written
// out, and the shared random sample, whose texts the C library's strtod
// reads back to their bits; each read from a value set to kSentinel.
TEST(ConfigText, ReadsNumbersToTheLastBit) {
  const auto read = [](std::string_view text) {
    Config config = SampleConfig();
    EXPECT_TRUE(ApplyConfigText(config, R"({"value":7.5})", "a", nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), kSentinel);
    EXPECT_TRUE(ApplyConfigText(config, "{\"value\":" + std::string(text) + "}",
                                "b", nullptr)
                    .ok());
    EXPECT_EQ(config.OriginOf("value")->name, "b");
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kText);
    return Bits(*config.GetNumber("value"));
  };
  for (const Special& s : kSpecials) {
    SCOPED_TRACE(s.text);
    EXPECT_EQ(read(s.text), s.bits);
  }
  for (const auto& [text, bits] : RandomSample()) {
    SCOPED_TRACE(text);
    ASSERT_EQ(Bits(std::strtod(text.c_str(), nullptr)), bits);
    ASSERT_EQ(read(text), bits);
  }
}

// Locales whose decimal separator is not '.', built by foundation.io's
// fixture imce.foundation.io.locales and named in IMCE_IO_TEST_LOCALES.
TEST(ConfigText, ReadsNumbersAlikeInEveryLocale) {
  // The test's process has one thread.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char* names = std::getenv("IMCE_IO_TEST_LOCALES");
  if (names == nullptr || *names == '\0') {
    GTEST_SKIP() << "no test locales were built (IMCE_IO_TEST_LOCALES)";
  }
  std::string_view list(names);
  while (!list.empty()) {
    const std::size_t comma = list.find(',');
    const std::string name(list.substr(0, comma));
    list = comma == std::string_view::npos ? std::string_view()
                                           : list.substr(comma + 1);
    using LocaleHandle = decltype(uselocale(nullptr));
    const LocaleHandle locale =
        newlocale(LC_NUMERIC_MASK, name.c_str(), nullptr);
    ASSERT_NE(locale, nullptr) << name;
    const LocaleHandle previous = uselocale(locale);
    // As above, one thread.
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    EXPECT_STRNE(localeconv()->decimal_point, ".") << name;
    Config config = SampleConfig();  // value 0, mesh.size 0.5
    EXPECT_TRUE(ApplyConfigText(config,
                                R"({"value":0.1,"mesh":{"size":-2.5e-3}})", "a",
                                nullptr)
                    .ok());
    EXPECT_EQ(Bits(*config.GetNumber("value")), UINT64_C(0x3FB999999999999A));
    EXPECT_EQ(Bits(*config.GetNumber("mesh.size")),
              UINT64_C(0xBF647AE147AE147B));
    ConfigDiagnostic diagnostic;
    EXPECT_FALSE(
        ApplyConfigText(config, R"({"value":1,5})", "a", &diagnostic).ok());
    EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kSyntax);
    // The command line sets value from 7.5 to 0.1.
    EXPECT_TRUE(ApplyConfigText(config, R"({"value":7.5})", "a", nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), kSentinel);
    const std::string_view args[] = {"--value=0.1"};
    EXPECT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
    EXPECT_EQ(Bits(*config.GetNumber("value")), UINT64_C(0x3FB999999999999A));
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kCommandLine);
    Result<std::string> written =
        WriteConfigJson(config, ConfigRedaction::kReveal);
    ASSERT_TRUE(written.ok());
    EXPECT_NE(written->find(R"("value":0.1,"verbose")"), std::string::npos)
        << *written;
    uselocale(previous);
    freelocale(locale);
  }
}

TEST(ConfigText, RefusedTextChangesNothing) {
  Config config = SampleConfig();
  ASSERT_TRUE(ApplyConfigText(config, R"({"value":2})", "first", nullptr).ok());
  const std::string before = State(config);
  // Valid members, a deprecated key among them, before the refusal.
  ConfigDiagnostic diagnostic;
  EXPECT_FALSE(ApplyConfigText(
                   config,
                   R"({"verbose":true,"solver":{"restart":5,"tolerance":7}})",
                   "second", &diagnostic)
                   .ok());
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kOutOfBounds);
  EXPECT_EQ(State(config), before);
  EXPECT_TRUE(config.notices().empty());
}

TEST(ConfigText, RecordsDeprecatedKeys) {
  Config config = SampleConfig();
  ASSERT_TRUE(ApplyConfigText(config, "{\"solver\":\n {\"restart\": 5}}",
                              "old.json", nullptr)
                  .ok());
  EXPECT_EQ(*config.GetInteger("solver.restart"), 5);
  ASSERT_EQ(config.notices().size(), 1U);
  const ConfigNotice& notice = config.notices()[0];
  EXPECT_EQ(notice.key, "solver.restart");
  EXPECT_EQ(notice.note, "use solver.gmres.restart");
  EXPECT_EQ(notice.origin.source, ConfigSource::kText);
  EXPECT_EQ(notice.origin.name, "old.json");
  EXPECT_EQ(notice.origin.line, 2U);
  EXPECT_EQ(notice.origin.column, 3U);
}

// Precedence default < text < command line, pair by pair, in both orders
// of the calls.
TEST(ConfigText, AppliesThePrecedenceOfSources) {
  const std::string_view args[] = {"--value=3"};
  {
    Config config = SampleConfig();  // text over default
    ASSERT_TRUE(ApplyConfigText(config, R"({"value":2})", "t", nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), 2.0);
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kText);
  }
  {
    Config config = SampleConfig();  // command line over default
    ASSERT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), 3.0);
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kCommandLine);
  }
  {
    Config config = SampleConfig();  // text, then command line
    ASSERT_TRUE(ApplyConfigText(config, R"({"value":2})", "t", nullptr).ok());
    ASSERT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), 3.0);
  }
  {
    Config config = SampleConfig();  // command line, then text
    ASSERT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
    ASSERT_TRUE(
        ApplyConfigText(config, R"({"value":2,"verbose":true})", "t", nullptr)
            .ok());
    EXPECT_EQ(*config.GetNumber("value"), 3.0);
    EXPECT_EQ(config.OriginOf("value")->source, ConfigSource::kCommandLine);
    EXPECT_TRUE(*config.GetBool("verbose"));  // not shadowed: applied.
    // A shadowed value is still checked.
    ConfigDiagnostic diagnostic;
    EXPECT_FALSE(
        ApplyConfigText(config, R"({"value":true})", "t", &diagnostic).ok());
    EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kWrongType);
  }
  {
    Config config = SampleConfig();  // a later text over an earlier one
    ASSERT_TRUE(ApplyConfigText(config, R"({"value":2})", "t1", nullptr).ok());
    ASSERT_TRUE(ApplyConfigText(config, R"({"value":4})", "t2", nullptr).ok());
    EXPECT_EQ(*config.GetNumber("value"), 4.0);
    EXPECT_EQ(config.OriginOf("value")->name, "t2");
  }
  {
    Config config = SampleConfig();  // a shadowed deprecated key notifies
    const std::string_view restart[] = {"--solver.restart=7"};
    ASSERT_TRUE(ApplyCommandLine(config, restart, nullptr, nullptr).ok());
    ASSERT_TRUE(
        ApplyConfigText(config, R"({"solver":{"restart":5}})", "t", nullptr)
            .ok());
    EXPECT_EQ(*config.GetInteger("solver.restart"), 7);
    ASSERT_EQ(config.notices().size(), 2U);
    EXPECT_EQ(config.notices()[0].origin.source, ConfigSource::kCommandLine);
    EXPECT_EQ(config.notices()[0].origin.argument, 0U);
    const ConfigNotice& shadowed = config.notices()[1];
    EXPECT_EQ(shadowed.key, "solver.restart");
    EXPECT_EQ(shadowed.note, "use solver.gmres.restart");
    EXPECT_EQ(shadowed.origin.source, ConfigSource::kText);
    EXPECT_EQ(shadowed.origin.name, "t");
    EXPECT_EQ(shadowed.origin.line, 1U);
    EXPECT_EQ(shadowed.origin.column, 12U);
    EXPECT_EQ(shadowed.origin.argument, 0U);
  }
}

// A refused text leaves views of string values valid (config.h: a view
// lives until the next successful Apply call).
TEST(ConfigText, RefusedTextKeepsViews) {
  Config config = SampleConfig();
  const Result<std::string_view> view = config.GetString("output.directory");
  ASSERT_TRUE(view.ok());
  EXPECT_FALSE(
      ApplyConfigText(config, R"({"output":{"directory":5}})", "a", nullptr)
          .ok());
  EXPECT_EQ(*view, "out");
  EXPECT_EQ(view->data(), config.GetString("output.directory")->data());
  // Moving the configuration keeps the value the view refers to.
  const Config moved = std::move(config);
  EXPECT_EQ(*view, "out");
  EXPECT_EQ(view->data(), moved.GetString("output.directory")->data());
}

TEST(ConfigText, RefusesBadSourceNames) {
  Config config = SampleConfig();
  EXPECT_EQ(ApplyConfigText(config, "{}", "\xFF", nullptr).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ApplyConfigText(config, "{}",
                            std::string(kMaxConfigTextBytes + 1, 'n'), nullptr)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(ApplyConfigText(config, "{}",
                              std::string(kMaxConfigTextBytes, 'n'), nullptr)
                  .ok());
}

TEST(ConfigText, ReadsFiles) {
  // A new directory of this run, removed at the end.
  const std::filesystem::path dir =
      std::filesystem::path(testing::TempDir()) /
      ("imce_config_text_" + std::to_string(std::random_device{}()));
  ASSERT_TRUE(std::filesystem::create_directory(dir)) << dir;
  const std::filesystem::path path = dir / "run.json";
  {
    std::ofstream out(path, std::ios::binary);
    out << "{\n \"verbose\": true}\n";
  }
  Config config = SampleConfig();
  ASSERT_TRUE(ApplyConfigFile(config, path, nullptr).ok());
  EXPECT_TRUE(*config.GetBool("verbose"));
  EXPECT_EQ(config.OriginOf("verbose")->name, path.native());
  EXPECT_EQ(config.OriginOf("verbose")->line, 2U);
  EXPECT_EQ(config.OriginOf("verbose")->column, 2U);

  const std::string before = State(config);
  EXPECT_EQ(ApplyConfigFile(config, dir / "missing.json", nullptr).code(),
            ErrorCode::kIo);
  const std::filesystem::path large = dir / "large.json";
  {
    std::ofstream out(large, std::ios::binary);
    out << "{}" << std::string(kMaxConfigBytes - 1, ' ');
  }
  ConfigDiagnostic diagnostic;
  EXPECT_EQ(ApplyConfigFile(config, large, &diagnostic).code(),
            ErrorCode::kConfiguration);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kTooLarge);
  EXPECT_EQ(diagnostic.line, 1U);
  EXPECT_EQ(diagnostic.column, 1U);
  const std::filesystem::path bad = dir / "bad.json";
  {
    std::ofstream out(bad, std::ios::binary);
    out << "{\"verbose\": 1}";
  }
  EXPECT_EQ(ApplyConfigFile(config, bad, &diagnostic).code(),
            ErrorCode::kConfiguration);
  EXPECT_EQ(diagnostic.refusal, ConfigRefusal::kWrongType);
  EXPECT_EQ(ApplyConfigFile(config, std::string("x\xFFy"), nullptr).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ApplyConfigFile(config, std::string("x\0y", 3), nullptr).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(State(config), before);
  std::filesystem::remove_all(dir);
}

}  // namespace
}  // namespace imce
