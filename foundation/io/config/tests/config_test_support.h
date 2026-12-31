// SPDX-License-Identifier: Apache-2.0
// Shared fixtures of the foundation.io config tests: the limits config.h
// promises, the refusal names it documents, a sample schema, the complete
// state of a configuration as text, and the numbers every reading path is
// tested with.
#ifndef IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/config/config.h"

namespace imce::config_test {

// The limits of config.h, written out, so that the boundary tests built
// from the constants test these numbers.
static_assert(kMaxConfigBytes == 1048576);
static_assert(kMaxConfigArguments == 4096);
static_assert(kMaxConfigKeyBytes == 128);
static_assert(kMaxConfigSegments == 8);
static_assert(kMaxConfigKeys == 1024);
static_assert(kMaxConfigStringBytes == 65536);
static_assert(kMaxConfigTextBytes == 1024);
static_assert(kMaxConfigChoices == 64);
static_assert(kMaxConfigExcerptBytes == 64);

// The names config.h documents for ConfigRefusalName().
inline std::string_view ExpectedName(ConfigRefusal refusal) {
  using R = ConfigRefusal;
  switch (refusal) {
    case R::kNone:
      return "none";
    case R::kTooLarge:
      return "too large";
    case R::kInvalidUtf8:
      return "invalid UTF-8";
    case R::kSyntax:
      return "syntax";
    case R::kUnterminatedString:
      return "unterminated string";
    case R::kInvalidEscape:
      return "invalid escape";
    case R::kTrailingContent:
      return "trailing content";
    case R::kUnsupportedValue:
      return "unsupported value";
    case R::kKeyTooLong:
      return "key too long";
    case R::kUnknownKey:
      return "unknown key";
    case R::kDuplicateKey:
      return "duplicate key";
    case R::kWrongType:
      return "wrong type";
    case R::kIntegerOverflow:
      return "integer overflow";
    case R::kNumberRange:
      return "number out of range";
    case R::kOutOfBounds:
      return "out of bounds";
    case R::kNotAChoice:
      return "not a choice";
    case R::kStringTooLong:
      return "string too long";
    case R::kMissingValue:
      return "missing value";
    case R::kShortOption:
      return "short option";
    case R::kUnexpectedValue:
      return "unexpected value";
  }
  return "unknown refusal";
}

inline constexpr std::array<std::string_view, 3> kMethods = {"cg", "gmres",
                                                             "bicgstab"};

// The keys of the sample schema, in byte order.
inline constexpr std::array<std::string_view, 10> kSampleKeys = {
    "mesh.offset",
    "mesh.size",
    "output.directory",
    "service.token",
    "solver.max_iterations",
    "solver.method",
    "solver.restart",
    "solver.tolerance",
    "value",
    "verbose"};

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

// A sample configuration with values from a text and a command line and
// two notices: the starting state of the refusal tests.
inline Config PreparedConfig() {
  Config config = SampleConfig();
  EXPECT_TRUE(
      ApplyConfigText(
          config,
          R"({"solver":{"restart":5},"value":3,"service":{"token":"t0"}})",
          "prior.json", nullptr)
          .ok());
  const std::string_view args[] = {"--solver.restart=6", "--mesh.size=0.25"};
  EXPECT_TRUE(ApplyCommandLine(config, args, nullptr, nullptr).ok());
  EXPECT_EQ(config.notices().size(), 2U);
  return config;
}

inline std::string OriginText(const ConfigOrigin& origin) {
  return std::to_string(static_cast<int>(origin.source)) + "|" + origin.name +
         "|" + std::to_string(origin.line) + "|" +
         std::to_string(origin.column) + "|" + std::to_string(origin.argument);
}

// Every value (sensitive values revealed), every field of every origin and
// of every notice: the complete state of a sample configuration.
inline std::string State(const Config& config) {
  Result<std::string> text = RenderConfig(config, ConfigRedaction::kReveal);
  EXPECT_TRUE(text.ok());
  std::string state = text.ok() ? *text : std::string("<failed>");
  for (std::string_view key : kSampleKeys) {
    const Result<ConfigOrigin> origin = config.OriginOf(key);
    EXPECT_TRUE(origin.ok()) << key;
    state += std::string(key) + " " +
             (origin.ok() ? OriginText(*origin) : std::string("?")) + "\n";
  }
  for (const ConfigNotice& notice : config.notices()) {
    state += "notice " + notice.key + "|" + notice.note + "|" +
             OriginText(notice.origin) + "\n";
  }
  return state;
}

// A number text with the 64 bits it denotes, written out by hand.
struct Special {
  const char* text;
  std::uint64_t bits;
};

inline constexpr std::array<Special, 12> kSpecials = {{
    {"0.1", UINT64_C(0x3FB999999999999A)},
    {"-0.0", UINT64_C(0x8000000000000000)},
    {"-0", UINT64_C(0x8000000000000000)},
    {"0", 0},
    {"1", UINT64_C(0x3FF0000000000000)},
    {"5e-324", 1},
    {"2.4703282292062328e-324", 1},  // rounds up to the least subnormal.
    {"2.2250738585072014e-308", UINT64_C(0x0010000000000000)},
    {"1.7976931348623157e308", UINT64_C(0x7FEFFFFFFFFFFFFF)},
    {"-1.7976931348623157E+308", UINT64_C(0xFFEFFFFFFFFFFFFF)},
    {"9007199254740993", UINT64_C(0x4340000000000000)},  // ties to even.
    {"1e23", UINT64_C(0x44B52D02C7E14AF6)},
}};

// A value set before each reading, which no special and no sample member
// equals, so that an ignored assignment shows.
inline constexpr double kSentinel = 7.5;

inline std::uint64_t Bits(double x) { return std::bit_cast<std::uint64_t>(x); }

// The finite doubles other than kSentinel among 20000 random 64-bit
// patterns from a fixed seed, as texts of 17 significant digits (which
// identify a double) with their bits: the same sample for every reading
// path.
inline std::vector<std::pair<std::string, std::uint64_t>> RandomSample() {
  std::vector<std::pair<std::string, std::uint64_t>> sample;
  std::mt19937_64 engine(20261231);
  for (int i = 0; i < 20000; ++i) {
    const std::uint64_t bits = engine();
    const double x = std::bit_cast<double>(bits);
    if (!std::isfinite(x) || x == kSentinel) {
      continue;
    }
    std::array<char, 40> text{};
    std::snprintf(text.data(), text.size(), "%.17g", x);
    sample.emplace_back(text.data(), bits);
  }
  return sample;
}

}  // namespace imce::config_test

#endif  // IMCE_FOUNDATION_IO_CONFIG_TESTS_CONFIG_TEST_SUPPORT_H_
