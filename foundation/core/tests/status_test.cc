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
#include <utility>

#include "imce/foundation/core/result.h"

namespace {

using imce::ErrorCode;
using imce::Result;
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

// The text of imce::ToString, which must succeed here.
std::string Text(const Status& status) {
  Result<std::string> text = imce::ToString(status);
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::move(text).value() : std::string();
}

// Copying, moving and assigning a Status neither throw nor allocate
// (status.h).
static_assert(std::is_nothrow_copy_constructible_v<Status>);
static_assert(std::is_nothrow_copy_assignable_v<Status>);
static_assert(std::is_nothrow_move_constructible_v<Status>);
static_assert(std::is_nothrow_move_assignable_v<Status>);

TEST(Status, DefaultAndOkAreOkWithoutDiagnostics) {
  for (const Status& status :
       {Status(), Status::Ok(), Status(ErrorCode::kOk)}) {
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(status.code(), ErrorCode::kOk);
    EXPECT_TRUE(status.message().empty());
    EXPECT_TRUE(status.provider().empty());
    EXPECT_EQ(status.native_code(), 0);
    EXPECT_EQ(Text(status), "ok");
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
      EXPECT_EQ(Text(Status(entry.code)), entry.name);
    }
  }
}

TEST(Status, ToStringCoversEachCombinationOfDiagnostics) {
  EXPECT_EQ(Text(Status(ErrorCode::kIo)), "io");
  EXPECT_EQ(Text(Status(ErrorCode::kIo, "disk full")), "io: disk full");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "", "cuda")), "provider [cuda]");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "", "cuda", -3)),
            "provider [cuda:-3]");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "", "", 7)),
            "provider [native:7]");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "launch", "cuda", 2)),
            "provider [cuda:2]: launch");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "launch", "", 2)),
            "provider [native:2]: launch");
  EXPECT_EQ(Text(Status(ErrorCode::kProvider, "launch", "cuda")),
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

// Moving transfers code, native code and diagnostics and leaves the source
// OK; a view taken before the move stays valid while the destination holds
// the diagnostics block (status.h).
TEST(Status, MoveConstructionLeavesTheSourceOk) {
  Status source(ErrorCode::kIo, "disk full", "posix", 7);
  const std::string_view message = source.message();
  const Status destination(std::move(source));
  EXPECT_EQ(destination.code(), ErrorCode::kIo);
  EXPECT_EQ(destination.native_code(), 7);
  EXPECT_EQ(destination.provider(), "posix");
  EXPECT_EQ(message, "disk full");
  // The moved-from state is specified: OK with no diagnostics.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(source.ok());
  EXPECT_EQ(source.native_code(), 0);
  EXPECT_TRUE(source.message().empty());
  EXPECT_TRUE(source.provider().empty());
}

TEST(Status, MoveAssignmentLeavesTheSourceOk) {
  Status source(ErrorCode::kProvider, "launch", "cuda", -2);
  const std::string_view provider = source.provider();
  Status destination(ErrorCode::kShape, "old");
  destination = std::move(source);
  EXPECT_EQ(destination.code(), ErrorCode::kProvider);
  EXPECT_EQ(destination.native_code(), -2);
  EXPECT_EQ(destination.message(), "launch");
  EXPECT_EQ(provider, "cuda");
  // The moved-from state is specified: OK with no diagnostics.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(source.ok());
  EXPECT_EQ(source.native_code(), 0);
  EXPECT_TRUE(source.message().empty());
  EXPECT_TRUE(source.provider().empty());
}

TEST(Status, SelfMoveAssignmentChangesNothing) {
  Status status(ErrorCode::kEncoding, "bad byte", "utf8", 9);
  Status& alias = status;
  status = std::move(alias);
  EXPECT_EQ(status.code(), ErrorCode::kEncoding);
  EXPECT_EQ(status.native_code(), 9);
  EXPECT_EQ(status.message(), "bad byte");
  EXPECT_EQ(status.provider(), "utf8");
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
  return Report(R"(code_ != ErrorCode::kOk \|\| \(message\.empty\(\) && )"
                R"(provider\.empty\(\) && native_code_ == 0\))",
                R"(status\.cc)",
                "an OK Status cannot carry failure diagnostics");
}

// The pattern matches one report and nothing else: not two reports in a
// row, not a report with text before or after it. The death tests below
// match standard error with the same regular-expression engine.
TEST(StatusDeathTest, ReportPatternMatchesExactlyOneReport) {
  const std::string report =
      "IMCE assertion failed: code_ != ErrorCode::kOk || (message.empty() && "
      "provider.empty() && native_code_ == 0) at /src/foundation/core/src/"
      "status.cc:64: an OK Status cannot carry failure diagnostics\n";
  const testing::internal::RE pattern(OkWithDiagnostics());
  EXPECT_TRUE(testing::internal::RE::PartialMatch(report, pattern));
  EXPECT_FALSE(testing::internal::RE::PartialMatch(report + report, pattern));
  EXPECT_FALSE(testing::internal::RE::PartialMatch("x" + report, pattern));
  EXPECT_FALSE(testing::internal::RE::PartialMatch(report + "x", pattern));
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
