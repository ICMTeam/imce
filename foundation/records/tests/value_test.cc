// SPDX-License-Identifier: Apache-2.0
// Exact JSON values of contract documents (CTX-F-RECORDS A1): the reader
// agrees with the reference reader of contracts/validator.py on every read
// case of records_reference.h (generated from it, not from this code),
// except the cases the C++ reader refuses on purpose; numbers keep their
// text and are compared by exact value; the writer is canonical and its
// text reads back as an equal value.
#include "imce/foundation/records/value.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "records_reference.h"

namespace imce {
namespace {

using records_reference::kReadCases;

Result<RecordValue> Read(std::string_view text) { return ReadRecordText(text); }

TEST(RecordText, AgreesWithTheReferenceReader) {
  int readable = 0;
  int refused = 0;
  int refused_on_purpose = 0;
  for (const records_reference::ReadCase& read_case : kReadCases) {
    const bool expected = read_case.readable && !read_case.refused_in_cxx;
    const Result<RecordValue> value = Read(read_case.text);
    EXPECT_EQ(value.ok(), expected) << read_case.text;
    if (!value.ok()) {
      EXPECT_EQ(value.status().code(), ErrorCode::kEncoding) << read_case.text;
      ++(read_case.refused_in_cxx ? refused_on_purpose : refused);
      continue;
    }
    ++readable;
    // The canonical text reads back as an equal value and is a fixed point.
    const Result<std::string> text = WriteRecordText(*value);
    ASSERT_TRUE(text.ok());
    const Result<RecordValue> again = Read(*text);
    ASSERT_TRUE(again.ok()) << *text;
    EXPECT_TRUE(again->Equals(*value)) << *text;
    EXPECT_EQ(*WriteRecordText(*again), *text);
  }
  std::printf(
      "read cases: %d readable, %d refused as by the reference, %d "
      "refused on purpose\n",
      readable, refused, refused_on_purpose);
  EXPECT_GT(readable, 30);
  EXPECT_GT(refused, 30);
  EXPECT_EQ(refused_on_purpose, 7);
}

// A refusal names the byte offset where the text stops being acceptable,
// also for text that is not valid UTF-8 (counted in bytes, not code points).
TEST(RecordText, RefusalsNameTheByteOffset) {
  const auto message = [](std::string_view text) {
    const Result<RecordValue> value = ReadRecordText(text);
    EXPECT_EQ(value.status().code(), ErrorCode::kEncoding) << text;
    return std::string(value.status().message());
  };
  EXPECT_NE(message("[1,\xFF]").find("not valid UTF-8 at byte 3"),
            std::string::npos);
  EXPECT_NE(message("[\"\xC3\xA9\",\"\xED\xA0\x80\"]")
                .find("not valid UTF-8 at byte 7"),
            std::string::npos);
  EXPECT_NE(message("[1,]").find("at byte 3"), std::string::npos);
}

TEST(RecordText, CanonicalWriting) {
  const Result<RecordValue> value = Read(
      " {\"b\" : [1.50, -0, 1E+3, true, null], \"a\": \"q\\\"\\\\\\/\\u0001\\b"
      "\\f\\n\\r\\t\\u00e9\\ud83d\\ude00\", \"\": {}} ");
  ASSERT_TRUE(value.ok());
  EXPECT_EQ(*WriteRecordText(*value),
            "{\"\":{},\"a\":\"q\\\"\\\\/\\u0001\\b\\f\\n\\r\\t\xC3\xA9"
            "\xF0\x9F\x98\x80\",\"b\":[1.50,-0,1E+3,true,null]}");
  // The member order of the text is kept for reading by position.
  EXPECT_EQ(*value->KeyAt(0), "b");
  EXPECT_EQ(*value->KeyAt(2), "");
}

TEST(RecordNumber, KeepsItsTextAndExactValue) {
  struct Case {
    std::string_view text;
    bool integer;
  };
  for (const Case& c :
       {Case{"0", true}, Case{"-0", true}, Case{"0.0", true}, Case{"1.0", true},
        Case{"1e3", true}, Case{"25e-1", false},
        Case{"1.00000000000000001", false}, Case{"1e-400", false},
        Case{"1e400", true}, Case{"123456789012345678901234567890.0", true},
        Case{"-1.5E+1", true}, Case{"-15e-1", false}}) {
    const Result<RecordValue> number = MakeRecordNumber(c.text);
    ASSERT_TRUE(number.ok()) << c.text;
    EXPECT_EQ(number->kind(), RecordKind::kNumber);
    EXPECT_EQ(*number->AsNumberText(), c.text);
    EXPECT_EQ(*number->IsInteger(), c.integer) << c.text;
  }
  const auto equal = [](std::string_view a, std::string_view b) {
    return MakeRecordNumber(a)->Equals(*MakeRecordNumber(b));
  };
  EXPECT_TRUE(equal("1", "1.0"));
  EXPECT_TRUE(equal("1", "10e-1"));
  EXPECT_TRUE(equal("100", "1e2"));
  EXPECT_TRUE(equal("0", "-0.0e5"));
  EXPECT_TRUE(equal("1e400", "10e399"));
  EXPECT_FALSE(equal("1", "1.00000000000000001"));
  EXPECT_FALSE(equal("1e-400", "0"));
  EXPECT_FALSE(equal("1", "-1"));
  for (const std::string_view refused :
       {"", " 1", "1 ", "01", "+1", "1.", ".1", "1e", "--1", "NaN", "0x1",
        "1e10000", "1e-10000"}) {
    EXPECT_EQ(MakeRecordNumber(refused).status().code(), ErrorCode::kEncoding)
        << refused;
  }
  EXPECT_TRUE(MakeRecordNumber("1e9999").ok());
  EXPECT_TRUE(MakeRecordNumber("1e0000000000009999").ok());
  EXPECT_TRUE(MakeRecordNumber(std::string(100, '1')).ok());
  EXPECT_FALSE(MakeRecordNumber(std::string(101, '1')).ok());
}

TEST(RecordNumber, Conversions) {
  const auto number = [](std::string_view text) {
    return std::move(*MakeRecordNumber(text));
  };
  EXPECT_EQ(*number("0.1").AsDouble(), 0.1);
  EXPECT_EQ(*number("4.9e-324").AsDouble(),
            std::numeric_limits<double>::denorm_min());
  EXPECT_EQ(*number("1.7976931348623157e308").AsDouble(),
            std::numeric_limits<double>::max());
  EXPECT_TRUE(std::signbit(*number("-0.0").AsDouble()));
  EXPECT_EQ(*number("0e-500").AsDouble(), 0.0);
  EXPECT_EQ(number("1e-400").AsDouble().status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(number("1e400").AsDouble().status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(number("1.8e308").AsDouble().status().code(), ErrorCode::kOverflow);

  EXPECT_EQ(*number("9223372036854775807").AsInt64(),
            std::numeric_limits<std::int64_t>::max());
  EXPECT_EQ(*number("-9223372036854775808").AsInt64(),
            std::numeric_limits<std::int64_t>::min());
  EXPECT_EQ(*number("-92233720368547758.08e2").AsInt64(),
            std::numeric_limits<std::int64_t>::min());
  EXPECT_EQ(number("9223372036854775808").AsInt64().status().code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(number("-9223372036854775809").AsInt64().status().code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(*number("1e2").AsInt64(), 100);
  EXPECT_EQ(*number("-0").AsInt64(), 0);
  EXPECT_EQ(number("1.5").AsInt64().status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(*number("18446744073709551615").AsUint64(),
            std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(*number("1844674407370955161.5e1").AsUint64(),
            std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(number("18446744073709551616").AsUint64().status().code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(number("1e9999").AsUint64().status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(number("-1").AsUint64().status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(*number("-0.0").AsUint64(), 0U);
  EXPECT_EQ(number("1e-400").AsUint64().status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RecordValue::Bool(true).AsInt64().status().code(),
            ErrorCode::kInvalidState);
}

TEST(RecordValue, EqualityIsJsonEquality) {
  const auto equal = [](std::string_view a, std::string_view b) {
    return Read(a)->Equals(*Read(b));
  };
  EXPECT_TRUE(equal(R"({"a":1,"b":[1,{"c":null}]})",
                    R"({"b":[1.0,{"c":null}],"a":10e-1})"));
  EXPECT_FALSE(equal(R"({"a":1})", R"({"a":1,"b":1})"));
  EXPECT_FALSE(equal(R"({"a":1,"c":1})", R"({"a":1,"b":1})"));
  EXPECT_FALSE(equal("[1,2]", "[2,1]"));
  EXPECT_FALSE(equal("[1]", "[1,1]"));
  EXPECT_FALSE(equal("true", "1"));
  EXPECT_FALSE(equal("false", "0"));
  EXPECT_FALSE(equal("null", "false"));
  EXPECT_FALSE(equal("\"1\"", "1"));
  EXPECT_TRUE(equal("\"\\u00e9\"", "\"\xC3\xA9\""));
  EXPECT_FALSE(equal("\"e\\u0301\"", "\"\xC3\xA9\""));
}

TEST(RecordValue, BuildingAndAccess) {
  Result<RecordValue> object = MakeRecordObject();
  ASSERT_TRUE(object.ok());
  ASSERT_TRUE(object->Set("b", RecordValue::Bool(true)).ok());
  ASSERT_TRUE(object->Set("a", std::move(*MakeRecordString("x"))).ok());
  // Replacing keeps the member's place.
  ASSERT_TRUE(object->Set("b", std::move(*MakeRecordNumber("2"))).ok());
  ASSERT_EQ(object->size(), 2U);
  EXPECT_EQ(*object->KeyAt(0), "b");
  EXPECT_EQ(*(*object->At(0))->AsNumberText(), "2");
  EXPECT_EQ(*(*object->Find("a"))->AsString(), "x");
  EXPECT_EQ(object->Find("c").status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->KeyAt(2).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->At(2).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(object->Set("\xFF", RecordValue::Null()).code(),
            ErrorCode::kEncoding);
  EXPECT_EQ(object->Append(RecordValue::Null()).code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(MakeRecordString("\xC0\xAF").status().code(), ErrorCode::kEncoding);
  EXPECT_EQ(RecordValue::Null().Find("a").status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().KeyAt(0).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().At(0).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().AsBool().status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().AsString().status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().AsNumberText().status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecordValue::Null().size(), 0U);
  EXPECT_EQ(*WriteRecordText(*object), R"({"a":"x","b":2})");

  // Moves leave null; a clone is equal and keeps the number texts.
  RecordValue moved = std::move(*object);
  EXPECT_EQ(object->kind(),
            RecordKind::kNull);  // NOLINT(bugprone-use-after-move)
  const Result<RecordValue> clone = CloneRecordValue(moved);
  ASSERT_TRUE(clone.ok());
  EXPECT_TRUE(clone->Equals(moved));
  EXPECT_EQ(*WriteRecordText(*clone), *WriteRecordText(moved));
}

// A scalar inside 256 arrays is accepted, inside 257 refused, whether read
// or built.
TEST(RecordValue, NestingIsBounded) {
  RecordValue value = std::move(*MakeRecordNumber("1"));
  for (int level = 0; level < kMaxRecordDepth; ++level) {
    Result<RecordValue> array = MakeRecordArray();
    ASSERT_TRUE(array.ok());
    ASSERT_TRUE(array->Append(std::move(value)).ok()) << level;
    value = std::move(*array);
  }
  Result<RecordValue> outer = MakeRecordArray();
  EXPECT_EQ(outer->Append(std::move(value)).code(),
            ErrorCode::kInvalidArgument);
  Result<RecordValue> object = MakeRecordObject();
  Result<RecordValue> deep =
      Read(std::string(256, '[') + std::string(256, ']'));
  ASSERT_TRUE(deep.ok());
  EXPECT_EQ(object->Set("k", std::move(*deep)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_FALSE(Read(std::string(257, '[') + std::string(257, ']')).ok());
}

TEST(RecordValue, ConvertsWithFoundationIoJson) {
  const Result<Json> json =
      ParseJson(R"({"b":1.5,"a":[1,-0.0,18446744073709551615,1e-5],"c":"s"})");
  ASSERT_TRUE(json.ok());
  const Result<RecordValue> value = RecordValueFromJson(*json);
  ASSERT_TRUE(value.ok());
  EXPECT_EQ(*WriteRecordText(*value), *WriteJson(*json));
  const Result<Json> back = RecordValueToJson(*value);
  ASSERT_TRUE(back.ok());
  EXPECT_TRUE(back->Equals(*json));
  EXPECT_EQ(RecordValueToJson(*Read("[1e400]")).status().code(),
            ErrorCode::kEncoding);
  EXPECT_EQ(RecordValueToJson(*Read("123456789012345678901234567890"))
                .status()
                .code(),
            ErrorCode::kEncoding);
}

}  // namespace
}  // namespace imce
