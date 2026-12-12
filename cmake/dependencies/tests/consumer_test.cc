// SPDX-License-Identifier: Apache-2.0
// Consumer test of ADR 0003 (CTX-DEPS A2): the pinned GoogleTest and
// nlohmann_json build and link, they are the versions pinned in
// docs/dependencies.json, and they provide what their consumers rely on.
// CMake passes the pins (IMCE_PINNED_*), the version GoogleTest's fetched
// source declares (IMCE_SOURCE_GOOGLETEST), whether nvcc compiles this
// file (IMCE_EXPECT_NVCC) and the configured C++ compiler's family and major
// version (IMCE_EXPECT_CXX_ID, IMCE_EXPECT_CXX_MAJOR).

#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <limits>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>

namespace {

TEST(Pins, NlohmannJsonHeaderIsThePinnedVersion) {
  const nlohmann::json meta = nlohmann::json::meta();
  EXPECT_EQ(meta["version"]["string"].get<std::string>(),
            std::string_view{IMCE_PINNED_NLOHMANN_JSON});
}

TEST(Pins, GoogleTestSourceIsThePinnedVersion) {
  EXPECT_EQ(std::string_view{IMCE_SOURCE_GOOGLETEST},
            std::string_view{IMCE_PINNED_GOOGLETEST});
}

TEST(Build, CompiledByTheExpectedCompiler) {
#ifdef __CUDACC__
  constexpr int kNvcc = 1;
#else
  constexpr int kNvcc = 0;
#endif
  EXPECT_EQ(kNvcc, IMCE_EXPECT_NVCC);
}

TEST(Build, CompiledByTheConfiguredCompilerFamilyAndMajorVersion) {
#ifdef __clang__
  constexpr std::string_view kFamily{"Clang"};
  constexpr int kMajor = __clang_major__;
#elif defined(__GNUC__)
  constexpr std::string_view kFamily{"GNU"};
  constexpr int kMajor = __GNUC__;
#else
  constexpr std::string_view kFamily{"other"};
  constexpr int kMajor = 0;
#endif
  EXPECT_EQ(kFamily, std::string_view{IMCE_EXPECT_CXX_ID});
  EXPECT_EQ(kMajor, IMCE_EXPECT_CXX_MAJOR);
}

// Typed tests: later array tests are typed over CPU and GPU memory.
template <typename Scalar>
class TypedSum : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(TypedSum, Scalars);

TYPED_TEST(TypedSum, AddsExactlyRepresentableValues) {
  const TypeParam half{0.5};
  EXPECT_EQ(half + half, TypeParam{1});
}

// Run records need numbers that read back bit for bit.
TEST(Json, DoublesRoundTripBitForBit) {
  const double values[] = {0.1,
                           1.0 / 3.0,
                           -0.0,
                           std::numeric_limits<double>::max(),
                           std::numeric_limits<double>::denorm_min(),
                           std::numeric_limits<double>::lowest()};
  for (const double value : values) {
    const std::string text = nlohmann::json(value).dump();
    const nlohmann::json back = nlohmann::json::parse(text, nullptr, false);
    ASSERT_FALSE(back.is_discarded()) << text;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(back.get<double>()),
              std::bit_cast<std::uint64_t>(value))
        << text;
  }
}

// The shortest decimal that reads back as the double nearest 0.1 is "0.1"
// (IEEE 754 binary64; Python's repr(0.1) gives the same).
TEST(Json, WritesTheShortestRoundTripDecimal) {
  EXPECT_EQ(nlohmann::json(0.1).dump(), "0.1");
}

// The public API of IMCE does not throw: malformed input must be reported
// without an exception.
TEST(Json, ReportsMalformedInputWithoutThrowing) {
  const nlohmann::json bad = nlohmann::json::parse(R"({"a": )", nullptr, false);
  EXPECT_TRUE(bad.is_discarded());
}

// Records are written with their keys in a fixed order.
TEST(Json, OrderedJsonKeepsInsertionOrder) {
  nlohmann::ordered_json record;
  record["z"] = 1;
  record["a"] = 2;
  EXPECT_EQ(record.dump(), R"({"z":1,"a":2})");
}

#ifdef IMCE_TIDY_MUTANT
// The control of imce.dependencies.tidy_mutant: an implicit int-to-bool
// conversion, which clang-tidy must report.
[[maybe_unused]] bool TidyMutant(int value) { return value; }
#endif

}  // namespace
