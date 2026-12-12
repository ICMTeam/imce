// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/core/types_extents_test.cc
// Tests of the index types and the checked integer operations (CTX-F-CORE).
// Expected values are the exact integer results, compared with the limits of
// the destination type.
#include "imce/foundation/core/types.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <type_traits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace {

using imce::ErrorCode;

static_assert(std::is_same_v<imce::index_t, std::int64_t>);
static_assert(std::is_same_v<imce::extent_t, std::int64_t>);
static_assert(std::is_same_v<imce::stride_t, std::int64_t>);
static_assert(std::is_same_v<imce::rank_t, std::uint32_t>);
static_assert(imce::kDynamicExtent == -1);
static_assert(imce::CheckedInteger<int>);
static_assert(imce::CheckedInteger<std::uint8_t>);
static_assert(!imce::CheckedInteger<const std::uint8_t>);
static_assert(!imce::CheckedInteger<volatile int>);
static_assert(!imce::CheckedInteger<bool>);
static_assert(!imce::CheckedInteger<double>);
static_assert(!imce::CheckedInteger<char>);
static_assert(!imce::CheckedInteger<wchar_t>);
static_assert(!imce::CheckedInteger<char8_t>);
static_assert(!imce::CheckedInteger<char16_t>);
static_assert(!imce::CheckedInteger<char32_t>);
static_assert(imce::CheckedInteger<signed char>);
static_assert(imce::CheckedInteger<unsigned char>);

template <typename T>
void ExpectValue(const imce::Result<T>& result, T expected) {
  ASSERT_TRUE(result.ok()) << imce::ErrorCodeName(result.status().code());
  EXPECT_EQ(*result, expected);
}

template <typename T>
void ExpectOverflow(const imce::Result<T>& result) {
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.status().code(), ErrorCode::kOverflow);
}

TEST(CheckedCast, ConvertsRepresentableValues) {
  ExpectValue(imce::CheckedCast<std::int8_t>(127), std::int8_t{127});
  ExpectValue(imce::CheckedCast<std::int8_t>(-128), std::int8_t{-128});
  ExpectValue(imce::CheckedCast<std::uint32_t>(std::int64_t{4294967295}),
              std::uint32_t{4294967295U});
  ExpectValue(
      imce::CheckedCast<std::int64_t>(std::uint64_t{9223372036854775807U}),
      std::int64_t{9223372036854775807});
}

TEST(CheckedCast, RefusesValuesOutsideTheDestination) {
  ExpectOverflow(imce::CheckedCast<std::int8_t>(128));
  ExpectOverflow(imce::CheckedCast<std::int8_t>(-129));
  ExpectOverflow(imce::CheckedCast<std::uint32_t>(-1));
  ExpectOverflow(imce::CheckedCast<std::uint32_t>(std::int64_t{4294967296}));
  ExpectOverflow(
      imce::CheckedCast<std::int64_t>(std::uint64_t{9223372036854775808U}));
}

TEST(CheckedAdd, SignedSumsAtAndBeyondTheLimits) {
  constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
  constexpr std::int32_t kMin = std::numeric_limits<std::int32_t>::min();
  ExpectValue(imce::CheckedAdd(kMax - 1, 1), kMax);
  ExpectValue(imce::CheckedAdd(kMin + 1, -1), kMin);
  ExpectValue(imce::CheckedAdd(kMax, kMin), -1);
  ExpectOverflow(imce::CheckedAdd(kMax, 1));
  ExpectOverflow(imce::CheckedAdd(kMin, -1));
}

TEST(CheckedAdd, UnsignedSumsAtAndBeyondTheLimit) {
  constexpr std::uint16_t kMax = std::numeric_limits<std::uint16_t>::max();
  ExpectValue(imce::CheckedAdd<std::uint16_t>(kMax - 1, 1), kMax);
  ExpectOverflow(imce::CheckedAdd<std::uint16_t>(kMax, 1));
}

TEST(CheckedMultiply, ZeroAndSignedProductsInEveryQuadrant) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  ExpectValue(imce::CheckedMultiply<std::int64_t>(0, kMin), std::int64_t{0});
  ExpectValue(imce::CheckedMultiply<std::int64_t>(kMax, 0), std::int64_t{0});
  ExpectValue(imce::CheckedMultiply<std::int64_t>(-1, kMax), -kMax);
  ExpectOverflow(imce::CheckedMultiply<std::int64_t>(-1, kMin));
  ExpectOverflow(imce::CheckedMultiply<std::int64_t>(kMin, -1));
  // 2^31 * 2^31 = 2^62 fits; 2^32 * 2^31 = 2^63 does not.
  constexpr std::int64_t kTwo31 = std::int64_t{1} << 31;
  constexpr std::int64_t kTwo32 = std::int64_t{1} << 32;
  ExpectValue(imce::CheckedMultiply(kTwo31, kTwo31), std::int64_t{1} << 62);
  ExpectOverflow(imce::CheckedMultiply(kTwo32, kTwo31));      // + * +
  ExpectValue(imce::CheckedMultiply(kTwo32, -kTwo31), kMin);  // + * -: -2^63
  ExpectOverflow(imce::CheckedMultiply(kTwo32, -kTwo32));     // + * -
  ExpectOverflow(imce::CheckedMultiply(-kTwo32, kTwo32));     // - * +
  ExpectValue(imce::CheckedMultiply(-kTwo31, -kTwo31), std::int64_t{1} << 62);
  ExpectOverflow(imce::CheckedMultiply(-kTwo32, -kTwo31));  // - * -
}

TEST(CheckedMultiply, UnsignedProductsAtAndBeyondTheLimit) {
  constexpr std::uint8_t kMax = std::numeric_limits<std::uint8_t>::max();
  ExpectValue(imce::CheckedMultiply<std::uint8_t>(15, 17), kMax);
  ExpectOverflow(imce::CheckedMultiply<std::uint8_t>(16, 16));
}

}  // namespace
