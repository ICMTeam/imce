// SPDX-License-Identifier: Apache-2.0
// JSON values: bit-exact round trips of numbers and integers, the canonical
// text, the accessors and every refusal of ParseJson().
#include "imce/foundation/io/json.h"

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace {

Json NumberOf(double value) {
  Result<Json> json = MakeJsonNumber(value);
  EXPECT_TRUE(json.ok()) << value;
  return json.ok() ? std::move(*json) : Json();
}

Json StringOf(std::string_view text) {
  Result<Json> json = MakeJsonString(text);
  EXPECT_TRUE(json.ok()) << text;
  return json.ok() ? std::move(*json) : Json();
}

std::string Write(const Json& value) {
  const Result<std::string> text = WriteJson(value);
  EXPECT_TRUE(text.ok());
  return text.ok() ? *text : std::string();
}

ErrorCode ParseCode(std::string_view text) {
  return ParseJson(text).status().code();
}

// Writes `value` as a number, checks that the text reads back with strtod
// and with ParseJson() to the same bits.
void ExpectNumberRoundTrip(double value) {
  const Json json = NumberOf(value);
  const std::string text = Write(json);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(std::strtod(text.c_str(), nullptr)),
            std::bit_cast<std::uint64_t>(value))
      << text;
  const Result<Json> parsed = ParseJson(text);
  ASSERT_TRUE(parsed.ok()) << text;
  ASSERT_EQ(parsed->kind(), JsonKind::kNumber) << text;
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*parsed->AsNumber()),
            std::bit_cast<std::uint64_t>(value))
      << text;
  EXPECT_TRUE(parsed->Equals(json)) << text;
}

TEST(Json, SpecialNumbersRoundTrip) {
  using Limits = std::numeric_limits<double>;
  for (const double value :
       {0.0, -0.0, 1.0, -1.0, 0.1, 1.0 / 3.0, 1e21, 1e22, 123456789012345680.0,
        0x1p53 + 2.0, Limits::min(), -Limits::min(), Limits::denorm_min(),
        -Limits::denorm_min(), Limits::max(), -Limits::max(), Limits::epsilon(),
        std::nextafter(1.0, 2.0), std::nextafter(Limits::min(), 0.0)}) {
    ExpectNumberRoundTrip(value);
  }
}

// Finite doubles of uniformly random bit patterns (fixed seed), so every
// exponent, sign and subnormals are covered.
TEST(Json, RandomNumbersRoundTrip) {
  constexpr int kCount = 200000;
  std::mt19937_64 generator(20261215U);
  int checked = 0;
  while (checked < kCount) {
    const double value = std::bit_cast<double>(generator());
    if (!std::isfinite(value)) {
      continue;
    }
    ExpectNumberRoundTrip(value);
    ++checked;
    if (::testing::Test::HasFailure()) {
      return;
    }
  }
}

TEST(Json, NumbersAreWrittenAsNumbers) {
  EXPECT_EQ(Write(NumberOf(1.0)), "1.0");
  EXPECT_EQ(Write(NumberOf(-0.0)), "-0.0");
  EXPECT_EQ(Write(NumberOf(0.1)), "0.1");
  EXPECT_EQ(Write(NumberOf(1e22)), "1e+22");
  EXPECT_EQ(Write(NumberOf(5e-324)), "5e-324");
  EXPECT_EQ(ParseJson("1.0")->kind(), JsonKind::kNumber);
  EXPECT_EQ(ParseJson("1e2")->kind(), JsonKind::kNumber);
  EXPECT_EQ(ParseJson("1")->kind(), JsonKind::kInteger);
}

TEST(Json, NonFiniteNumbersAreRefused) {
  EXPECT_EQ(
      MakeJsonNumber(std::numeric_limits<double>::quiet_NaN()).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      MakeJsonNumber(std::numeric_limits<double>::infinity()).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      MakeJsonNumber(-std::numeric_limits<double>::infinity()).status().code(),
      ErrorCode::kInvalidArgument);
}

TEST(Json, IntegerExtremesRoundTrip) {
  struct Case {
    std::string_view text;
    bool fits_int64;
  };
  for (const Case c :
       {Case{"0", true}, Case{"-1", true}, Case{"9223372036854775807", true},
        Case{"-9223372036854775808", true}, Case{"9223372036854775808", false},
        Case{"18446744073709551615", false}}) {
    const Result<Json> parsed = ParseJson(c.text);
    ASSERT_TRUE(parsed.ok()) << c.text;
    EXPECT_EQ(parsed->kind(), JsonKind::kInteger);
    EXPECT_EQ(Write(*parsed), c.text);
    EXPECT_EQ(parsed->AsInt64().ok(), c.fits_int64) << c.text;
  }
  EXPECT_EQ(*ParseJson("9223372036854775807")->AsInt64(),
            std::numeric_limits<std::int64_t>::max());
  EXPECT_EQ(*ParseJson("-9223372036854775808")->AsInt64(),
            std::numeric_limits<std::int64_t>::min());
  EXPECT_EQ(*ParseJson("18446744073709551615")->AsUint64(),
            std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(ParseJson("18446744073709551615")->AsInt64().status().code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(ParseJson("-1")->AsUint64().status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(Write(*ParseJson("-0")), "0");
  EXPECT_TRUE(Json::Unsigned(5).Equals(Json::Integer(5)));
  EXPECT_FALSE(Json::Integer(1).Equals(NumberOf(1.0)));
}

TEST(Json, CanonicalText) {
  const Result<Json> parsed = ParseJson(
      " { \"b\" : [ 1 , 2.5 , true , null ] ,\n\t\"a\" : \"x\\u0041\\n\" ,"
      " \"\\u00e9\" : { } , \"A\" : [ ] , \"c\" : false } ");
  ASSERT_TRUE(parsed.ok());
  EXPECT_EQ(Write(*parsed),
            "{\"A\":[],\"a\":\"xA\\n\",\"b\":[1,2.5,true,null],\"c\":false,"
            "\"\xc3\xa9\":{}}");
}

TEST(Json, StringEscapes) {
  const std::string text =
      std::string("q\"r\\s/\b\f\n\r\t") + '\0' + "\x01\x1f\x7f\xe2\x82\xac";
  const Json json = StringOf(text);
  const std::string written = Write(json);
  EXPECT_EQ(written,
            "\"q\\\"r\\\\s/\\b\\f\\n\\r\\t\\u0000\\u0001\\u001f\x7f"
            "\xe2\x82\xac\"");
  const Result<Json> parsed = ParseJson(written);
  ASSERT_TRUE(parsed.ok());
  EXPECT_EQ(*parsed->AsString(), text);
  EXPECT_EQ(*ParseJson("\"\\ud83d\\ude00\"")->AsString(), "\xf0\x9f\x98\x80");
}

TEST(Json, BuildAccessAndClone) {
  Result<Json> object = MakeJsonObject();
  ASSERT_TRUE(object.ok());
  Result<Json> array = MakeJsonArray();
  ASSERT_TRUE(array.ok());
  ASSERT_TRUE(array->Append(Json::Integer(-3)).ok());
  ASSERT_TRUE(array->Append(StringOf("s")).ok());
  ASSERT_TRUE(object->Set("z", std::move(*array)).ok());
  ASSERT_TRUE(object->Set("m", Json::Bool(true)).ok());
  ASSERT_TRUE(object->Set("a", Json::Null()).ok());
  ASSERT_TRUE(object->Set("m", Json::Bool(false)).ok());
  EXPECT_EQ(object->size(), 3U);
  EXPECT_EQ(*object->KeyAt(0), "a");
  EXPECT_EQ(*object->KeyAt(2), "z");
  EXPECT_EQ(Write(*object), "{\"a\":null,\"m\":false,\"z\":[-3,\"s\"]}");
  const Result<const Json*> z = object->Find("z");
  ASSERT_TRUE(z.ok());
  EXPECT_EQ((*z)->size(), 2U);
  EXPECT_EQ(*(*(*z)->At(0))->AsInt64(), -3);
  EXPECT_EQ(*(*object->At(1))->AsBool(), false);
  EXPECT_EQ(object->Find("y").status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->At(3).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->KeyAt(3).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->Append(Json()).code(), ErrorCode::kInvalidState);
  EXPECT_EQ(object->Set("\xff", Json()).code(), ErrorCode::kEncoding);
  EXPECT_EQ((*z)->KeyAt(0).status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ((*z)->Find("a").status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json().At(0).status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json().AsBool().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json().AsNumber().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json().AsString().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json().AsInt64().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(Json::Integer(1).AsNumber().status().code(),
            ErrorCode::kInvalidState);

  Result<Json> copy = CloneJson(*object);
  ASSERT_TRUE(copy.ok());
  EXPECT_TRUE(copy->Equals(*object));
  ASSERT_TRUE(copy->Set("a", Json::Integer(0)).ok());
  EXPECT_FALSE(copy->Equals(*object));

  Json moved(std::move(*copy));
  EXPECT_EQ(copy->kind(), JsonKind::kNull);  // NOLINT(bugprone-use-after-move)
  EXPECT_EQ(moved.size(), 3U);
  EXPECT_EQ(MakeJsonString("\xc0\xaf").status().code(), ErrorCode::kEncoding);
}

TEST(Json, NumbersCompareByBits) {
  EXPECT_FALSE(NumberOf(0.0).Equals(NumberOf(-0.0)));
  EXPECT_TRUE(NumberOf(0.5).Equals(NumberOf(0.5)));
}

TEST(Json, Refusals) {
  for (const std::string_view text :
       {"",         " ",         "nul",      "[1,]",     "{\"a\":1,}",
        "{a:1}",    "'a'",       "NaN",      "Infinity", "-Infinity",
        "[1] 2",    "01",        "1.",       ".5",       "+1",
        "0x10",     "/* c */ 1", "[1] // c", R"("\x")",  "\"a\nb\"",
        "{\"a\" 1}"}) {
    EXPECT_EQ(ParseCode(text), ErrorCode::kEncoding) << '"' << text << '"';
  }
  // Invalid UTF-8: a lone continuation byte, an overlong form, an encoded
  // surrogate, a code point above U+10FFFF, a truncated sequence, an
  // unpaired surrogate escape, and the same in a key.
  for (const std::string_view text :
       {"\"\x80\"", "\"\xc0\xaf\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\"",
        "\"\xe2\x82\"", R"("\ud800")", R"("\udc00")", "{\"\xff\":1}"}) {
    EXPECT_EQ(ParseCode(text), ErrorCode::kEncoding) << text;
  }
  EXPECT_EQ(ParseCode("{\"a\":1,\"b\":2,\"a\":3}"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("[{\"k\":{},\"k\":[]}]"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("18446744073709551616"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("-9223372036854775809"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("100000000000000000000000"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("1e309"), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode("-1e309"), ErrorCode::kEncoding);
  // Underflow is not a refusal: the nearest double is 0 or a subnormal.
  EXPECT_TRUE(ParseJson("1e-400").ok());
}

std::string Nested(int depth) {
  return std::string(static_cast<std::size_t>(depth), '[') +
         std::string(static_cast<std::size_t>(depth), ']');
}

TEST(Json, DepthLimit) {
  const Result<Json> deepest = ParseJson(Nested(kMaxJsonDepth));
  ASSERT_TRUE(deepest.ok());
  EXPECT_EQ(Write(*deepest), Nested(kMaxJsonDepth));
  EXPECT_EQ(ParseCode(Nested(kMaxJsonDepth + 1)), ErrorCode::kEncoding);
  EXPECT_EQ(
      ParseCode(std::string(static_cast<std::size_t>(kMaxJsonDepth) + 1U, '[')),
      ErrorCode::kEncoding);

  // A value built deeper than the limit is refused by the writer.
  Json value;
  for (int i = 0; i <= kMaxJsonDepth; ++i) {
    Result<Json> array = MakeJsonArray();
    ASSERT_TRUE(array.ok());
    ASSERT_TRUE(array->Append(std::move(value)).ok());
    value = std::move(*array);
  }
  EXPECT_EQ(WriteJson(value).status().code(), ErrorCode::kEncoding);
}

TEST(JsonFile, RoundTrip) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "imce foundation io json.json";
  const Result<Json> value =
      ParseJson("{\"x\":[0.1,-0.0,18446744073709551615]}");
  ASSERT_TRUE(value.ok());
  ASSERT_TRUE(WriteJsonFile(path, *value).ok());
  const Result<std::string> text = ReadTextFile(path, 1024);
  ASSERT_TRUE(text.ok());
  EXPECT_EQ(*text, "{\"x\":[0.1,-0.0,18446744073709551615]}\n");
  const Result<Json> read = ReadJsonFile(path, 1024);
  ASSERT_TRUE(read.ok());
  EXPECT_TRUE(read->Equals(*value));
  EXPECT_EQ(ReadJsonFile(path, 4).status().code(), ErrorCode::kOverflow);
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
  EXPECT_EQ(ReadJsonFile(path, 1024).status().code(), ErrorCode::kIo);
}

}  // namespace
}  // namespace imce
