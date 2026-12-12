// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/core/status_result_test.cc
// Tests of Status and ErrorCode (CTX-F-CORE A1). Expected names, numbers and
// formats are those stated in imce/foundation/core/status.h.
#include "imce/foundation/core/status.h"

#include <gtest/gtest.h>

#include <csignal>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

using imce::ErrorCode;
using imce::Status;

static_assert(std::is_same_v<std::underlying_type_t<ErrorCode>, std::uint32_t>);
static_assert(std::is_nothrow_default_constructible_v<Status>);
static_assert(noexcept(Status(ErrorCode::kIo)));

struct CodeAndName {
  ErrorCode code;
  std::uint32_t number;
  std::string_view name;
};

constexpr CodeAndName kCodes[] = {
    {ErrorCode::kOk, 0, "ok"},
    {ErrorCode::kInvalidArgument, 1, "invalid-argument"},
    {ErrorCode::kShape, 2, "shape"},
    {ErrorCode::kIndex, 3, "index"},
    {ErrorCode::kOverflow, 4, "overflow"},
    {ErrorCode::kInvalidState, 5, "invalid-state"},
    {ErrorCode::kAllocation, 6, "allocation"},
    {ErrorCode::kMemoryAccess, 7, "memory-access"},
    {ErrorCode::kMemoryTransfer, 8, "memory-transfer"},
    {ErrorCode::kUnsupported, 9, "unsupported"},
    {ErrorCode::kUnavailable, 10, "unavailable"},
    {ErrorCode::kProvider, 11, "provider"},
    {ErrorCode::kNumerical, 12, "numerical"},
    {ErrorCode::kConfiguration, 13, "configuration"},
    {ErrorCode::kIo, 14, "io"},
    {ErrorCode::kEndOfFile, 15, "end-of-file"},
    {ErrorCode::kEncoding, 16, "encoding"},
    {ErrorCode::kVersion, 17, "version"},
    {ErrorCode::kInternal, 18, "internal"},
};

TEST(ErrorCode, EveryCodeHasItsStableNumberAndName) {
  for (const CodeAndName& entry : kCodes) {
    EXPECT_EQ(static_cast<std::uint32_t>(entry.code), entry.number);
    EXPECT_EQ(imce::ErrorCodeName(entry.code), entry.name);
  }
}

// The casts produce values outside the enumeration on purpose: the test is
// of the documented answer for them.
TEST(ErrorCode, ValueOutsideTheEnumerationIsUnknown) {
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ(imce::ErrorCodeName(static_cast<ErrorCode>(19)), "unknown");
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ(imce::ErrorCodeName(static_cast<ErrorCode>(0xFFFFFFFFU)),
            "unknown");
}

TEST(Status, DefaultAndOkAreOkWithoutDiagnostics) {
  for (const Status& status :
       {Status(), Status::Ok(), Status(ErrorCode::kOk)}) {
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(status.code(), ErrorCode::kOk);
    EXPECT_TRUE(status.message().empty());
    EXPECT_TRUE(status.provider().empty());
    EXPECT_EQ(status.native_code(), 0);
    EXPECT_EQ(status.ToString(), "ok");
  }
}

TEST(Status, FailureKeepsEveryField) {
  const Status status(ErrorCode::kProvider, "bad call", "test-provider", -127);
  EXPECT_FALSE(status.ok());
  EXPECT_EQ(status.code(), ErrorCode::kProvider);
  EXPECT_EQ(status.message(), "bad call");
  EXPECT_EQ(status.provider(), "test-provider");
  EXPECT_EQ(status.native_code(), -127);
}

TEST(Status, EveryCodeOtherThanOkIsAFailure) {
  for (const CodeAndName& entry : kCodes) {
    if (entry.code != ErrorCode::kOk) {
      EXPECT_FALSE(Status(entry.code).ok()) << entry.name;
      EXPECT_EQ(Status(entry.code).ToString(), entry.name);
    }
  }
}

TEST(Status, ToStringCoversEachCombinationOfDiagnostics) {
  EXPECT_EQ(Status(ErrorCode::kIo).ToString(), "io");
  EXPECT_EQ(Status(ErrorCode::kIo, "disk full").ToString(), "io: disk full");
  EXPECT_EQ(Status(ErrorCode::kProvider, "", "cuda").ToString(),
            "provider [cuda]");
  EXPECT_EQ(Status(ErrorCode::kProvider, "", "cuda", -3).ToString(),
            "provider [cuda:-3]");
  EXPECT_EQ(Status(ErrorCode::kProvider, "", "", 7).ToString(),
            "provider [native:7]");
  EXPECT_EQ(Status(ErrorCode::kProvider, "launch", "cuda", 2).ToString(),
            "provider [cuda:2]: launch");
  EXPECT_EQ(Status(ErrorCode::kProvider, "launch", "", 2).ToString(),
            "provider [native:2]: launch");
  EXPECT_EQ(Status(ErrorCode::kProvider, "launch", "cuda").ToString(),
            "provider [cuda]: launch");
}

TEST(Status, CopiesAreIndependent) {
  Status original(ErrorCode::kIo, "first");
  const Status copy = original;
  original = Status(ErrorCode::kShape, "second");
  EXPECT_EQ(copy.code(), ErrorCode::kIo);
  EXPECT_EQ(copy.message(), "first");
  EXPECT_EQ(original.code(), ErrorCode::kShape);
}

// The complete report of imce::AssertionFailure, one line on standard
// error: `expression` and `message` are regular expressions, `file` the
// name of the source file (a regular expression, matched at the end of the
// path).
std::string Report(std::string_view expression, std::string_view file,
                   std::string_view message = {}) {
  std::string pattern = "^IMCE assertion failed: ";
  pattern.append(expression);
  pattern.append(" at [^\n]*");
  pattern.append(file);
  pattern.append(":[0-9]+");
  if (!message.empty()) {
    pattern.append(": ");
    pattern.append(message);
  }
  pattern.append("\n$");
  return pattern;
}

std::string OkWithDiagnostics() {
  return Report(".*", R"(status\.cc)",
                "an OK Status cannot carry failure diagnostics");
}

TEST(StatusDeathTest, OkWithAMessageAborts) {
  EXPECT_EXIT(static_cast<void>(Status(ErrorCode::kOk, "message")),
              testing::KilledBySignal(SIGABRT), OkWithDiagnostics());
}

TEST(StatusDeathTest, OkWithAProviderAborts) {
  EXPECT_EXIT(static_cast<void>(Status(ErrorCode::kOk, "", "provider")),
              testing::KilledBySignal(SIGABRT), OkWithDiagnostics());
}

TEST(StatusDeathTest, OkWithANativeCodeAborts) {
  EXPECT_EXIT(static_cast<void>(Status(ErrorCode::kOk, "", "", 1)),
              testing::KilledBySignal(SIGABRT), OkWithDiagnostics());
}

}  // namespace
