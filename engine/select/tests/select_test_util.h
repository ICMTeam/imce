// SPDX-License-Identifier: Apache-2.0
// Helpers of the engine.select tests: reading repository JSON files (the
// frozen rule, benchmark A, the interface files) with foundation.io and
// loading the method cards of catalog/methods/ode.
#ifndef IMCE_ENGINE_SELECT_TESTS_SELECT_TEST_UTIL_H_
#define IMCE_ENGINE_SELECT_TESTS_SELECT_TEST_UTIL_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"

namespace imce::internal_engine_select_test {

// The largest file read (expected.json has about 0.2 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_SELECT_REPOSITORY) / relative;
}

inline Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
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

inline std::int64_t Integer(const Json& value) {
  const Result<std::int64_t> integer = value.AsInt64();
  EXPECT_TRUE(integer.ok());
  return integer.ok() ? *integer : -1;
}

inline const Json& Element(const Json& array, std::size_t index) {
  const Result<const Json*> found = array.At(index);
  EXPECT_TRUE(found.ok()) << index;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

// The strings of a JSON array, in order.
inline std::vector<std::string> Strings(const Json& array) {
  EXPECT_EQ(array.kind(), JsonKind::kArray);
  std::vector<std::string> out;
  out.reserve(array.size());
  for (std::size_t i = 0; i < array.size(); ++i) {
    out.push_back(Text(Element(array, i)));
  }
  return out;
}

// The method cards of catalog/methods/ode, sorted by id.
inline std::vector<MethodCard> OdeCards() {
  Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(Repository("catalog/methods/ode"));
  EXPECT_TRUE(cards.ok()) << cards.status().message();
  return cards.ok() ? std::move(cards).value() : std::vector<MethodCard>();
}

// A value of an enumeration outside its enumerators: what a refusal test is
// about.
template <typename Enum>
Enum OutOfRange(int value) {
  // A value outside the enumeration is what the refusal tests are about.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<Enum>(value);
}

}  // namespace imce::internal_engine_select_test

#endif  // IMCE_ENGINE_SELECT_TESTS_SELECT_TEST_UTIL_H_
