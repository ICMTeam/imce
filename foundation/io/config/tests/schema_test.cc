// SPDX-License-Identifier: Apache-2.0
// Tests of configuration schemas (config.h): one test case per refused
// declaration, the accepted boundaries, defaults and the getters.
#include <gtest/gtest.h>

#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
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

// A schema holding "verbose" (boolean) and "solver.tolerance" (number).
ConfigSchema Base() {
  ConfigSchema schema;
  EXPECT_TRUE(schema.AddBool("verbose", false, "Flag.").ok());
  EXPECT_TRUE(schema.AddNumber("solver.tolerance", 0.5, 0, 1, "Tol.").ok());
  return schema;
}

struct Declaration {
  const char* name;
  std::function<Status(ConfigSchema&)> add;
};

std::vector<Declaration> RefusedKeys() {
  const auto key = [](const std::string& k) {
    return [k](ConfigSchema& s) { return s.AddBool(k, false, "h"); };
  };
  return {
      {"empty key", key("")},
      {"upper-case key", key("A")},
      {"key starting with a digit", key("1a")},
      {"key starting with '_'", key("_a")},
      {"'-' in a key", key("a-b")},
      {"space in a key", key("a b")},
      {"non-ASCII key", key("\xC3\xA9")},
      {"trailing dot", key("a.")},
      {"leading dot", key(".a")},
      {"empty segment", key("a..b")},
      {"nine segments", key("a.b.c.d.e.f.g.h.i")},
      {"key of 129 bytes", key(std::string(129, 'k'))},
      {"reserved key help", key("help")},
      {"repeated key", key("verbose")},
      {"declared key as a section", key("verbose.x")},
      {"key that is a section", key("solver")},
  };
}

std::vector<Declaration> RefusedTexts() {
  static const std::string long_text(kMaxConfigTextBytes + 1, 't');
  return {
      {"line feed in help",
       [](ConfigSchema& s) { return s.AddBool("x", false, "a\nb"); }},
      {"invalid UTF-8 in help",
       [](ConfigSchema& s) { return s.AddBool("x", false, "a\xFF"); }},
      {"help of 1025 bytes",
       [](ConfigSchema& s) { return s.AddBool("x", false, long_text); }},
      {"tab in a deprecation note",
       [](ConfigSchema& s) {
         return s.AddBool("x", false, "h", {.deprecation = "a\tb"});
       }},
      {"deprecation note of 1025 bytes",
       [](ConfigSchema& s) {
         return s.AddBool("x", false, "h", {.deprecation = long_text});
       }},
      {"invalid UTF-8 in a deprecation note",
       [](ConfigSchema& s) {
         return s.AddBool("x", false, "h", {.deprecation = "\xC0\xAF"});
       }},
  };
}

std::vector<Declaration> RefusedBounds() {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  return {
      {"integer bounds not ordered",
       [](ConfigSchema& s) { return s.AddInteger("x", 0, 1, -1, "h"); }},
      {"integer default below",
       [](ConfigSchema& s) { return s.AddInteger("x", -2, -1, 1, "h"); }},
      {"integer default above",
       [](ConfigSchema& s) { return s.AddInteger("x", 2, -1, 1, "h"); }},
      {"NaN lower bound",
       [nan](ConfigSchema& s) { return s.AddNumber("x", 0, nan, 1, "h"); }},
      {"infinite upper bound",
       [inf](ConfigSchema& s) { return s.AddNumber("x", 0, 0, inf, "h"); }},
      {"NaN default",
       [nan](ConfigSchema& s) { return s.AddNumber("x", nan, 0, 1, "h"); }},
      {"number bounds not ordered",
       [](ConfigSchema& s) { return s.AddNumber("x", 0, 1, -1, "h"); }},
      {"number default above",
       [](ConfigSchema& s) { return s.AddNumber("x", 1.5, 0, 1, "h"); }},
      {"largest length above the limit",
       [](ConfigSchema& s) {
         return s.AddString("x", "", kMaxConfigStringBytes + 1, "h");
       }},
      {"string default too long",
       [](ConfigSchema& s) { return s.AddString("x", "abc", 2, "h"); }},
      {"string default not UTF-8",
       [](ConfigSchema& s) { return s.AddString("x", "\xFF", 8, "h"); }},
  };
}

std::vector<Declaration> RefusedChoices() {
  static const std::string_view two[] = {"a", "b"};
  static const std::string_view repeated[] = {"a", "b", "a"};
  static const std::string_view with_empty[] = {"a", ""};
  static const std::string_view with_newline[] = {"a", "b\n"};
  static const std::string_view with_bad[] = {"a", "b\xFF"};
  static const std::string long_text(kMaxConfigTextBytes + 1, 't');
  static const std::string_view with_long[] = {"a", long_text};
  static std::vector<std::string> many_strings;
  static std::vector<std::string_view> many;
  if (many.empty()) {
    many_strings.reserve(kMaxConfigChoices + 1);
    for (std::size_t i = 0; i <= kMaxConfigChoices; ++i) {
      many_strings.push_back("c" + std::to_string(i));
    }
    many.assign(many_strings.begin(), many_strings.end());
  }
  return {
      {"no choices",
       [](ConfigSchema& s) {
         return s.AddChoice("x", "a", std::span<const std::string_view>(), "h");
       }},
      {"too many choices",
       [](ConfigSchema& s) { return s.AddChoice("x", "c0", many, "h"); }},
      {"empty choice",
       [](ConfigSchema& s) { return s.AddChoice("x", "a", with_empty, "h"); }},
      {"repeated choice",
       [](ConfigSchema& s) { return s.AddChoice("x", "a", repeated, "h"); }},
      {"invalid UTF-8 in a choice",
       [](ConfigSchema& s) { return s.AddChoice("x", "a", with_bad, "h"); }},
      {"line feed in a choice",
       [](ConfigSchema& s) {
         return s.AddChoice("x", "a", with_newline, "h");
       }},
      {"choice of 1025 bytes",
       [](ConfigSchema& s) { return s.AddChoice("x", "a", with_long, "h"); }},
      {"default not a choice",
       [](ConfigSchema& s) { return s.AddChoice("x", "c", two, "h"); }},
  };
}

std::vector<Declaration> Refused() {
  std::vector<Declaration> all;
  for (auto* part :
       {&RefusedKeys, &RefusedTexts, &RefusedBounds, &RefusedChoices}) {
    for (Declaration& d : part()) {
      all.push_back(std::move(d));
    }
  }
  return all;
}

TEST(ConfigSchema, RefusesEachBadDeclaration) {
  for (const Declaration& d : Refused()) {
    SCOPED_TRACE(d.name);
    ConfigSchema schema = Base();
    EXPECT_EQ(d.add(schema).code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(schema.size(), 2U);
    // The schema still works: its help is unchanged.
    const ConfigSchema base = Base();
    EXPECT_EQ(*RenderConfigHelp(schema), *RenderConfigHelp(base));
  }
}

TEST(ConfigSchema, NamesEachRefusal) {
  for (int i = 0; i <= static_cast<int>(ConfigRefusal::kUnexpectedValue); ++i) {
    const auto refusal = static_cast<ConfigRefusal>(i);
    EXPECT_EQ(ConfigRefusalName(refusal), config_test::ExpectedName(refusal))
        << i;
  }
  EXPECT_EQ(ConfigRefusalName(static_cast<ConfigRefusal>(200)),
            "unknown refusal");
}

TEST(ConfigSchema, AcceptsTheBoundaries) {
  ConfigSchema schema;
  EXPECT_TRUE(schema.AddBool("a.b.c.d.e.f.g.h", false, "h").ok());
  EXPECT_TRUE(schema.AddBool(std::string(128, 'k'), false, "h").ok());
  EXPECT_TRUE(
      schema.AddBool("x", false, std::string(kMaxConfigTextBytes, 'h')).ok());
  EXPECT_TRUE(schema.AddBool("help.me", false, "h").ok());
  EXPECT_TRUE(schema.AddBool("a_b", false, "h").ok());
  EXPECT_TRUE(schema.AddString("s", "", kMaxConfigStringBytes, "h").ok());
  std::vector<std::string> names;
  names.reserve(kMaxConfigChoices);
  for (std::size_t i = 0; i < kMaxConfigChoices; ++i) {
    names.push_back("c" + std::to_string(i));
  }
  const std::vector<std::string_view> choices(names.begin(), names.end());
  EXPECT_TRUE(schema.AddChoice("c", "c63", choices, "h").ok());
  EXPECT_TRUE(
      schema.AddInteger("i", INT64_MIN, INT64_MIN, INT64_MAX, "h").ok());
  EXPECT_TRUE(schema.AddNumber("n", -DBL_MAX, -DBL_MAX, DBL_MAX, "h").ok());
  EXPECT_EQ(schema.size(), 9U);

  ConfigSchema full;
  for (std::size_t i = 0; i < kMaxConfigKeys; ++i) {
    ASSERT_TRUE(full.AddBool("k" + std::to_string(i), false, "h").ok());
  }
  const std::string help = *RenderConfigHelp(full);
  EXPECT_EQ(full.AddBool("last", false, "h").code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(full.size(), kMaxConfigKeys);
  EXPECT_EQ(*RenderConfigHelp(full), help);
}

TEST(ConfigSchema, ConfigurationsStartAtTheDefaults) {
  Config config = config_test::SampleConfig();
  EXPECT_FALSE(*config.GetBool("verbose"));
  EXPECT_EQ(*config.GetInteger("solver.max_iterations"), 100);
  EXPECT_EQ(*config.GetNumber("solver.tolerance"), 1e-8);
  EXPECT_EQ(*config.GetString("solver.method"), "cg");
  EXPECT_EQ(*config.GetString("output.directory"), "out");
  EXPECT_EQ(*config.GetString("service.token"), "");
  EXPECT_EQ(*config.GetInteger("mesh.offset"), 0);
  EXPECT_EQ(*config.GetNumber("mesh.size"), 0.5);
  for (const char* key : {"verbose", "value", "solver.method"}) {
    const Result<ConfigOrigin> origin = config.OriginOf(key);
    ASSERT_TRUE(origin.ok());
    EXPECT_EQ(origin->source, ConfigSource::kDefault);
  }
  EXPECT_TRUE(config.notices().empty());
}

TEST(ConfigSchema, GettersCheckKeyAndType) {
  Config config = config_test::SampleConfig();
  EXPECT_EQ(config.GetBool("nope").status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(config.GetBool("solver").status().code(),
            ErrorCode::kInvalidArgument);  // a section is not a key.
  EXPECT_EQ(config.OriginOf("nope").status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(config.GetBool("value").status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(config.GetInteger("value").status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(config.GetNumber("mesh.offset").status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(config.GetString("verbose").status().code(),
            ErrorCode::kInvalidState);
}

TEST(ConfigSchema, TheConfigurationOwnsItsSchema) {
  ConfigSchema schema;
  ASSERT_TRUE(schema.AddInteger("n", 4, 0, 9, "h").ok());
  Result<Config> made = MakeConfig(schema);
  ASSERT_TRUE(made.ok());
  Config config = std::move(*made);
  schema = ConfigSchema();  // the original goes away.
  const std::string_view args[] = {"--n=7"};
  ASSERT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
  EXPECT_EQ(*config.GetInteger("n"), 7);
  Result<Config> empty = MakeConfig(ConfigSchema());
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(*WriteConfigJson(*empty, ConfigRedaction::kRedact), "{}");
  EXPECT_EQ(*RenderConfig(*empty, ConfigRedaction::kRedact), "");
}

}  // namespace
}  // namespace imce
