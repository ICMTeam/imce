// SPDX-License-Identifier: Apache-2.0
// JSON values: bit-exact round trips of numbers and integers, the canonical
// text, the accessors and every refusal of ParseJson().
#include "imce/foundation/io/json.h"

#include <gtest/gtest.h>
// POSIX newlocale and uselocale are declared only by <locale.h>.
// NOLINTNEXTLINE(modernize-deprecated-headers)
#include <locale.h>
#include <unistd.h>

#include <bit>
#include <cfenv>
#include <clocale>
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
#include <thread>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "json_reference.h"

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

// Each integer with its expected int64 and uint64 readings, written
// independently of the code; kOverflow where the value is outside the type.
TEST(Json, IntegerExtremesRoundTrip) {
  // fits_* false: the reading is kOverflow and the value is not used.
  struct Case {
    std::string_view text;
    std::int64_t as_int64;
    std::uint64_t as_uint64;
    bool fits_int64;
    bool fits_uint64;
  };
  const Case cases[] = {
      {"0", 0, 0U, true, true},
      {"-1", -1, 0U, true, false},
      {"9223372036854775807", INT64_C(9223372036854775807),
       UINT64_C(9223372036854775807), true, true},
      {"-9223372036854775808", INT64_C(-9223372036854775807) - 1, 0U, true,
       false},
      {"9223372036854775808", 0, UINT64_C(9223372036854775808), false, true},
      {"18446744073709551615", 0, UINT64_C(18446744073709551615), false, true},
  };
  for (const Case& c : cases) {
    const Result<Json> parsed = ParseJson(c.text);
    ASSERT_TRUE(parsed.ok()) << c.text;
    EXPECT_EQ(parsed->kind(), JsonKind::kInteger) << c.text;
    EXPECT_EQ(Write(*parsed), c.text);
    const Result<std::int64_t> signed_value = parsed->AsInt64();
    if (c.fits_int64) {
      ASSERT_TRUE(signed_value.ok()) << c.text;
      EXPECT_EQ(*signed_value, c.as_int64) << c.text;
    } else {
      EXPECT_EQ(signed_value.status().code(), ErrorCode::kOverflow) << c.text;
    }
    const Result<std::uint64_t> unsigned_value = parsed->AsUint64();
    if (c.fits_uint64) {
      ASSERT_TRUE(unsigned_value.ok()) << c.text;
      EXPECT_EQ(*unsigned_value, c.as_uint64) << c.text;
    } else {
      EXPECT_EQ(unsigned_value.status().code(), ErrorCode::kOverflow) << c.text;
    }
    const Result<Json> clone = CloneJson(*parsed);
    ASSERT_TRUE(clone.ok());
    EXPECT_TRUE(clone->Equals(*parsed)) << c.text;
  }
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
  // A moved-from Json is null; the test reads that state.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_EQ(copy->kind(), JsonKind::kNull);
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

// The documented limit: a value inside 256 containers.
TEST(Json, DepthLimit) {
  static_assert(kMaxJsonDepth == 256);
  const Result<Json> deepest = ParseJson(Nested(256));
  ASSERT_TRUE(deepest.ok());
  EXPECT_EQ(Write(*deepest), Nested(256));
  EXPECT_EQ(ParseCode(Nested(257)), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode(std::string(257, '[')), ErrorCode::kEncoding);
  EXPECT_EQ(ParseCode(std::string(256, '[')), ErrorCode::kEncoding);

  const std::string null_inside_256 =
      std::string(256, '[') + "null" + std::string(256, ']');
  // Built values are bounded as read ones are: 256 nested arrays are
  // accepted and written, a 257th is refused, by Append and by Set, and the
  // value is unchanged.
  Json value;
  for (int i = 0; i < 256; ++i) {
    Result<Json> array = MakeJsonArray();
    ASSERT_TRUE(array.ok());
    ASSERT_TRUE(array->Append(std::move(value)).ok()) << i;
    value = std::move(*array);
  }
  EXPECT_EQ(Write(value), null_inside_256);
  Result<Json> outer = MakeJsonArray();
  ASSERT_TRUE(outer.ok());
  EXPECT_EQ(outer->Append(std::move(value)).code(),
            ErrorCode::kInvalidArgument);
  Result<Json> object = MakeJsonObject();
  ASSERT_TRUE(object.ok());
  // The refused Append left the value as it was.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_EQ(object->Set("a", std::move(value)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(outer->size(), 0U);
  EXPECT_EQ(object->size(), 0U);
  // The refused value was not moved and is still whole.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_EQ(Write(value), null_inside_256);
  // The read value of 256 levels is refused likewise, and a clone keeps
  // its depth.
  Result<Json> clone = CloneJson(*deepest);
  ASSERT_TRUE(clone.ok());
  EXPECT_EQ(outer->Append(std::move(*clone)).code(),
            ErrorCode::kInvalidArgument);
  // Strings and scalars are not containers: a string inside 255 arrays, as
  // read, cloned or built, may be wrapped in a 256th, but not a 257th.
  const std::string string_inside_255 =
      std::string(255, '[') + "\"s\"" + std::string(255, ']');
  Result<Json> read_string = ParseJson(string_inside_255);
  ASSERT_TRUE(read_string.ok());
  Result<Json> cloned_string = CloneJson(*read_string);
  ASSERT_TRUE(cloned_string.ok());
  Json built_string = StringOf("s");
  for (int i = 0; i < 255; ++i) {
    Result<Json> array = MakeJsonArray();
    ASSERT_TRUE(array.ok());
    ASSERT_TRUE(array->Append(std::move(built_string)).ok()) << i;
    built_string = std::move(*array);
  }
  for (Json* leaf_255 : {&*read_string, &*cloned_string, &built_string}) {
    Result<Json> wrapper = MakeJsonArray();
    ASSERT_TRUE(wrapper.ok());
    ASSERT_TRUE(wrapper->Append(std::move(*leaf_255)).ok());
    EXPECT_EQ(Write(*wrapper), "[" + string_inside_255 + "]");
    Result<Json> member = MakeJsonObject();
    ASSERT_TRUE(member.ok());
    Result<Json> again = CloneJson(*(*wrapper->At(0)));
    ASSERT_TRUE(again.ok());
    EXPECT_TRUE(member->Set("k", std::move(*again)).ok());
    Result<Json> too_deep = MakeJsonArray();
    ASSERT_TRUE(too_deep.ok());
    EXPECT_EQ(too_deep->Append(std::move(*wrapper)).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(too_deep->Append(std::move(*member)).code(),
              ErrorCode::kInvalidArgument);
  }
  // Replacing a deep member by a scalar lowers the object's nesting, so the
  // object can then be nested itself.
  Result<Json> shallow = ParseJson(Nested(255));
  ASSERT_TRUE(shallow.ok());
  ASSERT_TRUE(object->Set("a", std::move(*shallow)).ok());
  Result<Json> holder = MakeJsonArray();
  ASSERT_TRUE(holder.ok());
  Result<Json> copy = CloneJson(*object);
  ASSERT_TRUE(copy.ok());
  EXPECT_EQ(holder->Append(std::move(*copy)).code(),
            ErrorCode::kInvalidArgument);
  ASSERT_TRUE(object->Set("a", Json::Integer(1)).ok());
  EXPECT_TRUE(holder->Append(std::move(*object)).ok());
  EXPECT_EQ(Write(*holder), "[{\"a\":1}]");
}

// nlohmann_json's lexer ends the text at a NUL byte; such text is refused.
TEST(Json, NulBytesAreRefused) {
  for (const std::string& text :
       {std::string("1\0x", 3), std::string("[1]\0", 4), std::string("\0", 1),
        std::string("\"a\0\"", 4)}) {
    EXPECT_EQ(ParseCode(text), ErrorCode::kEncoding) << text.size();
  }
  EXPECT_EQ(*ParseJson(R"("a\u0000b")")->AsString(),
            std::string_view("a\0b", 3));
}

// Restores the rounding mode on destruction.
class RoundingMode {
 public:
  explicit RoundingMode(int mode) : saved_(std::fegetround()) {
    ok_ = std::fesetround(mode) == 0;
  }
  RoundingMode(const RoundingMode&) = delete;
  RoundingMode& operator=(const RoundingMode&) = delete;
  RoundingMode(RoundingMode&&) = delete;
  RoundingMode& operator=(RoundingMode&&) = delete;
  ~RoundingMode() { static_cast<void>(std::fesetround(saved_)); }
  [[nodiscard]] bool ok() const noexcept { return ok_; }

 private:
  int saved_;
  bool ok_ = false;
};

// The canonical text of each reference double (json_reference.h, computed
// in Python without this code) is written, and reads back to the same bits.
void ExpectReferenceTexts() {
  for (const internal_foundation_io_json_test::NumberText& reference :
       internal_foundation_io_json_test::kNumberTexts) {
    const double value = std::bit_cast<double>(reference.bits);
    EXPECT_EQ(Write(NumberOf(value)), reference.text);
    const Result<Json> parsed = ParseJson(reference.text);
    ASSERT_TRUE(parsed.ok()) << reference.text;
    ASSERT_EQ(parsed->kind(), JsonKind::kNumber) << reference.text;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*parsed->AsNumber()), reference.bits)
        << reference.text;
  }
}

TEST(Json, ReferenceNumberTexts) { ExpectReferenceTexts(); }

// Under each directed rounding mode numbers still read as rounded to
// nearest and are written as under rounding to nearest, and the caller's
// mode is restored.
TEST(Json, ReadingIgnoresTheRoundingMode) {
  // 0.1 rounded to nearest; 1e309, beyond the largest double, which
  // directed rounding would make finite.
  constexpr std::uint64_t kTenth = UINT64_C(0x3fb999999999999a);
  for (const int mode : {FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
    const RoundingMode rounding(mode);
    ASSERT_TRUE(rounding.ok());
    const Result<Json> tenth = ParseJson("0.1");
    ASSERT_TRUE(tenth.ok());
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*tenth->AsNumber()), kTenth);
    EXPECT_EQ(ParseCode("1e309"), ErrorCode::kEncoding);
    EXPECT_EQ(ParseCode("-1e309"), ErrorCode::kEncoding);
    ExpectReferenceTexts();
    EXPECT_EQ(std::fegetround(), mode);
  }
}

// Locales whose decimal separator is not '.', built for this test by the
// fixture imce.foundation.io.locales (CMakeLists.txt) and named in
// IMCE_IO_TEST_LOCALES; numbers are read and written as in the C locale,
// and the thread's locale is restored.
TEST(Json, ReadingIgnoresTheLocale) {
  // The test's process has one thread.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char* names = std::getenv("IMCE_IO_TEST_LOCALES");
  if (names == nullptr || *names == '\0') {
    GTEST_SKIP() << "no test locales were built (IMCE_IO_TEST_LOCALES)";
  }
  constexpr std::uint64_t kTenth = UINT64_C(0x3fb999999999999a);
  constexpr std::uint64_t kSmall = UINT64_C(0xbf647ae147ae147b);  // -2.5e-3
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
    const Result<Json> tenth = ParseJson("[0.1,-2.5e-3]");
    EXPECT_EQ(uselocale(nullptr), locale) << name;
    ASSERT_TRUE(tenth.ok()) << name;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*(*tenth->At(0))->AsNumber()),
              kTenth)
        << name;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*(*tenth->At(1))->AsNumber()),
              kSmall)
        << name;
    EXPECT_EQ(Write(*tenth), "[0.1,-0.0025]") << name;
    EXPECT_EQ(ParseCode("1,5"), ErrorCode::kEncoding) << name;
    ExpectReferenceTexts();
    uselocale(previous);
    freelocale(locale);
  }
}

// Parses on several threads at once give the same results as on one.
TEST(Json, ConcurrentParses) {
  constexpr int kThreads = 8;
  constexpr int kRounds = 20;
  std::vector<int> failures(kThreads, 0);
  {
    std::vector<std::jthread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
      threads.emplace_back([&failures, t] {
        for (int round = 0; round < kRounds; ++round) {
          for (const internal_foundation_io_json_test::NumberText& reference :
               internal_foundation_io_json_test::kNumberTexts) {
            const Result<Json> parsed = ParseJson(reference.text);
            if (!parsed.ok() || !parsed->AsNumber().ok() ||
                std::bit_cast<std::uint64_t>(*parsed->AsNumber()) !=
                    reference.bits) {
              ++failures[static_cast<std::size_t>(t)];
            }
          }
        }
      });
    }
  }
  for (int t = 0; t < kThreads; ++t) {
    EXPECT_EQ(failures[static_cast<std::size_t>(t)], 0) << t;
  }
}

TEST(Json, ContainersCannotHoldThemselves) {
  Result<Json> array = MakeJsonArray();
  ASSERT_TRUE(array.ok());
  // The moved-from value is the array itself, which the refusal leaves as
  // it was.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_EQ(array->Append(std::move(*array)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(array->kind(), JsonKind::kArray);
  EXPECT_EQ(array->size(), 0U);
  Result<Json> object = MakeJsonObject();
  ASSERT_TRUE(object.ok());
  // As above, for an object.
  // NOLINTNEXTLINE(bugprone-use-after-move)
  EXPECT_EQ(object->Set("a", std::move(*object)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(object->kind(), JsonKind::kObject);
  EXPECT_EQ(object->size(), 0U);
}

// A key that views a key of the same object stays valid while Set() grows
// the object. The keys are short enough to be held inside std::string
// (15 bytes or fewer), so moving the members on reallocation moves their
// bytes; each new key is a prefix of the longest key, viewed in place.
TEST(Json, SetWithAKeyOfTheSameObject) {
  Result<Json> object = MakeJsonObject();
  ASSERT_TRUE(object.ok());
  ASSERT_TRUE(object->Set(std::string(15, 'z'), Json::Integer(15)).ok());
  for (std::size_t length = 14; length >= 1; --length) {
    const Result<std::string_view> longest = object->KeyAt(object->size() - 1);
    ASSERT_TRUE(longest.ok());
    ASSERT_EQ(longest->size(), 15U);
    ASSERT_TRUE(object
                    ->Set(longest->substr(0, length),
                          Json::Integer(static_cast<std::int64_t>(length)))
                    .ok());
  }
  ASSERT_EQ(object->size(), 15U);
  for (std::size_t i = 0; i < 15U; ++i) {
    EXPECT_EQ(*object->KeyAt(i), std::string(i + 1, 'z'));
    EXPECT_EQ(*(*object->At(i))->AsInt64(), static_cast<std::int64_t>(i + 1));
  }
  // Replacing through a view of the key itself.
  const Result<std::string_view> first = object->KeyAt(0);
  ASSERT_TRUE(first.ok());
  ASSERT_TRUE(object->Set(*first, Json::Integer(-1)).ok());
  EXPECT_EQ(*(*object->Find("z"))->AsInt64(), -1);
}

TEST(JsonFile, RoundTrip) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() /
      ("imce foundation io " + std::to_string(::getpid()) + " json.json");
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
