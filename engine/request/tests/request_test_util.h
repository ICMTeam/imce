// SPDX-License-Identifier: Apache-2.0
// Helpers of the engine.request tests: reading repository JSON files with
// foundation.io (a reader independent of foundation.records, which the
// module uses), editing request texts and comparing violations.
#ifndef IMCE_ENGINE_REQUEST_TESTS_REQUEST_TEST_UTIL_H_
#define IMCE_ENGINE_REQUEST_TESTS_REQUEST_TEST_UTIL_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/records/schema.h"

namespace imce::internal_engine_request_test {

// The largest file read (the fixtures are below 20 kB).
inline constexpr std::size_t kMaxBytes = std::size_t{1} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_REQUEST_REPOSITORY) / relative;
}

inline Json ReadJson(const std::filesystem::path& path) {
  Result<Json> json = ReadJsonFile(path, kMaxBytes);
  EXPECT_TRUE(json.ok()) << path << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

inline std::string ReadText(const std::filesystem::path& path) {
  Result<std::string> text = ReadTextFile(path, kMaxBytes);
  EXPECT_TRUE(text.ok()) << path << ": " << text.status().message();
  return text.ok() ? std::move(text).value() : std::string();
}

inline const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline bool Has(const Json& object, std::string_view key) {
  return object.Find(key).ok();
}

inline std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

// A JSON number as a double; an integer (for example `10`) is converted.
inline double Number(const Json& value) {
  if (value.kind() == JsonKind::kInteger) {
    const Result<std::int64_t> integer = value.AsInt64();
    EXPECT_TRUE(integer.ok());
    return integer.ok() ? static_cast<double>(*integer) : std::nan("");
  }
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

inline const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

// `text` with its only occurrence of `from` replaced by `to`; a `from` that
// does not occur exactly once fails the test.
inline std::string Replace(std::string text, std::string_view from,
                           std::string_view to) {
  const std::size_t at = text.find(from);
  EXPECT_NE(at, std::string::npos) << from;
  if (at == std::string::npos) {
    return text;
  }
  EXPECT_EQ(text.find(from, at + 1), std::string::npos) << from;
  text.replace(at, from.size(), to);
  return text;
}

// The (pointer, keyword) pairs of violations.
using Reasons = std::multiset<std::pair<std::string, std::string>>;

inline Reasons ReasonsOf(const std::vector<RecordViolation>& violations) {
  Reasons out;
  for (const RecordViolation& violation : violations) {
    EXPECT_FALSE(violation.message.empty())
        << violation.pointer << " " << violation.keyword;
    out.emplace(violation.pointer, violation.keyword);
  }
  return out;
}

}  // namespace imce::internal_engine_request_test

#endif  // IMCE_ENGINE_REQUEST_TESTS_REQUEST_TEST_UTIL_H_
