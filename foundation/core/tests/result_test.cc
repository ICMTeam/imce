// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/core/status_result_test.cc
// Tests of Result<T> (CTX-F-CORE A1): every accessor on success, and every
// misuse that imce/foundation/core/result.h documents as aborting.
#include "imce/foundation/core/result.h"

#include <gtest/gtest.h>

#include <csignal>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/status.h"

namespace {

using imce::ErrorCode;
using imce::Result;
using imce::Status;

using MoveOnly = Result<std::unique_ptr<int>>;
static_assert(!std::is_copy_constructible_v<MoveOnly>);
static_assert(!std::is_copy_assignable_v<MoveOnly>);
static_assert(std::is_nothrow_move_constructible_v<MoveOnly>);
static_assert(std::is_nothrow_move_assignable_v<MoveOnly>);
static_assert(std::is_copy_constructible_v<Result<std::string>>);
// No exception leaves a Result operation (result.h).
static_assert(std::is_nothrow_copy_constructible_v<Result<std::string>>);
static_assert(std::is_nothrow_copy_assignable_v<Result<std::string>>);
static_assert(std::is_nothrow_move_constructible_v<Result<std::string>>);
static_assert(
    std::is_nothrow_constructible_v<Result<std::string>, const std::string&>);
static_assert(std::is_nothrow_constructible_v<Result<int>, Status>);

TEST(Result, ValueIsReachableThroughEveryAccessor) {
  Result<int> result(37);
  EXPECT_TRUE(result.ok());
  EXPECT_TRUE(result.status().ok());
  EXPECT_EQ(result.value(), 37);
  EXPECT_EQ(*result, 37);
  *result = 41;
  EXPECT_EQ(result.value(), 41);
  result.value() = 43;
  EXPECT_EQ(*result, 43);

  const Result<std::string> text(std::string("core"));
  EXPECT_EQ(text->size(), 4U);
  EXPECT_EQ(text.value(), "core");
  EXPECT_EQ(*text, "core");

  Result<std::string> mutable_text(std::string("ab"));
  mutable_text->push_back('c');
  EXPECT_EQ(*mutable_text, "abc");
}

TEST(Result, CopyOfASuccessOrAFailureKeepsItsContents) {
  Result<std::string> success(std::string("value"));
  const Result<std::string> success_copy(success);
  *success = "changed";
  ASSERT_TRUE(success_copy.ok());
  EXPECT_EQ(*success_copy, "value");
  EXPECT_EQ(*success, "changed");
  Result<std::string> failure{Status(ErrorCode::kIo, "lost")};
  const Result<std::string> failure_copy(failure);
  failure = Result<std::string>(std::string("recovered"));
  ASSERT_FALSE(failure_copy.ok());
  EXPECT_EQ(failure_copy.status().code(), ErrorCode::kIo);
  EXPECT_EQ(failure_copy.status().message(), "lost");
  EXPECT_EQ(*failure, "recovered");
}

// operator-> returns the address of the value even when the type overloads
// unary operator&.
struct OverloadsAddressOf {
  int field = 7;
  // The overload is what the test is about.
  // NOLINTNEXTLINE(google-runtime-operator)
  const OverloadsAddressOf* operator&() const { return nullptr; }
};

TEST(Result, MemberAccessIgnoresAnOverloadedAddressOf) {
  const Result<OverloadsAddressOf> result(OverloadsAddressOf{});
  ASSERT_NE(result.operator->(), nullptr);
  EXPECT_EQ(result->field, 7);
}

TEST(Result, CopyConstructsFromAnLvalue) {
  const std::string value = "kept";
  const Result<std::string> result(value);
  EXPECT_EQ(*result, "kept");
  EXPECT_EQ(value, "kept");
}

TEST(Result, MoveOnlyValueMovesOutOfATemporary) {
  MoveOnly result(std::make_unique<int>(73));
  MoveOnly moved(std::move(result));
  ASSERT_TRUE(moved.ok());
  EXPECT_EQ(**moved, 73);
  std::unique_ptr<int> out = std::move(moved).value();
  EXPECT_EQ(*out, 73);
  std::unique_ptr<int> star = *MoveOnly(std::make_unique<int>(5));
  EXPECT_EQ(*star, 5);
}

TEST(Result, FailureKeepsItsStatus) {
  const Result<int> failure(Status(ErrorCode::kUnavailable, "no device"));
  EXPECT_FALSE(failure.ok());
  EXPECT_EQ(failure.status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(failure.status().message(), "no device");
  const auto named = Result<int>::Failure(Status(ErrorCode::kShape));
  EXPECT_FALSE(named.ok());
  EXPECT_EQ(named.status().code(), ErrorCode::kShape);
}

TEST(Result, CopyAndAssignmentFollowTheContents) {
  Result<int> value(1);
  const Result<int> failure{Status(ErrorCode::kIo)};
  value = failure;
  EXPECT_FALSE(value.ok());
  EXPECT_EQ(value.status().code(), ErrorCode::kIo);
  value = Result<int>(2);
  ASSERT_TRUE(value.ok());
  EXPECT_EQ(*value, 2);
  EXPECT_TRUE(value.status().ok());
}

TEST(Result, StatusAsValueUsesFailureForFailures) {
  const Result<Status> value(Status::Ok());
  ASSERT_TRUE(value.ok());
  EXPECT_TRUE(value->ok());
  // A Status converts to Result<Status> as the value, even a failed one.
  const Result<Status> held{Status(ErrorCode::kIo)};
  ASSERT_TRUE(held.ok());
  EXPECT_EQ(held->code(), ErrorCode::kIo);
  const auto failure =
      Result<Status>::Failure(Status(ErrorCode::kInternal, "test failure"));
  EXPECT_FALSE(failure.ok());
  EXPECT_EQ(failure.status().code(), ErrorCode::kInternal);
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

// Reading a failed Result reports the Status message, or the code name when
// the message is empty, through the single assertion path, and aborts.
std::string MissingValue(std::string_view message) {
  return Report(R"(ok\(\))", R"(result\.h)", message);
}

Result<int> Failed() { return Status(ErrorCode::kUnavailable, "no device"); }

TEST(ResultDeathTest, ValueOfAFailureAborts) {
  Result<int> failure = Failed();
  EXPECT_EXIT(static_cast<void>(failure.value()),
              testing::KilledBySignal(SIGABRT), MissingValue("no device"));
}

TEST(ResultDeathTest, ConstValueOfAFailureAborts) {
  const Result<int> failure = Failed();
  EXPECT_EXIT(static_cast<void>(failure.value()),
              testing::KilledBySignal(SIGABRT), MissingValue("no device"));
}

TEST(ResultDeathTest, RvalueValueOfAFailureAborts) {
  EXPECT_EXIT(static_cast<void>(Failed().value()),
              testing::KilledBySignal(SIGABRT), MissingValue("no device"));
}

TEST(ResultDeathTest, DereferenceOfAFailureAborts) {
  Result<int> failure = Failed();
  const Result<int> constant = Failed();
  EXPECT_EXIT(static_cast<void>(*failure), testing::KilledBySignal(SIGABRT),
              MissingValue("no device"));
  EXPECT_EXIT(static_cast<void>(*constant), testing::KilledBySignal(SIGABRT),
              MissingValue("no device"));
  EXPECT_EXIT(static_cast<void>(*Failed()), testing::KilledBySignal(SIGABRT),
              MissingValue("no device"));
}

TEST(ResultDeathTest, MemberAccessOfAFailureAborts) {
  Result<std::string> failure(Status(ErrorCode::kUnavailable, "no device"));
  const Result<std::string> constant(
      Status(ErrorCode::kUnavailable, "no device"));
  EXPECT_EXIT(static_cast<void>(failure->size()),
              testing::KilledBySignal(SIGABRT), MissingValue("no device"));
  EXPECT_EXIT(static_cast<void>(constant->size()),
              testing::KilledBySignal(SIGABRT), MissingValue("no device"));
}

TEST(ResultDeathTest, FailureWithoutMessageReportsTheCodeName) {
  const Result<int> failure{Status(ErrorCode::kEndOfFile)};
  EXPECT_EXIT(static_cast<void>(failure.value()),
              testing::KilledBySignal(SIGABRT), MissingValue("end-of-file"));
}

std::string OkFailure() {
  return Report(".*", R"(result\.h)",
                "a failed Result requires a non-OK Status");
}

TEST(ResultDeathTest, ConstructionFromAnOkStatusAborts) {
  EXPECT_EXIT(static_cast<void>(Result<int>(Status::Ok())),
              testing::KilledBySignal(SIGABRT), OkFailure());
}

TEST(ResultDeathTest, FailureFromAnOkStatusAborts) {
  EXPECT_EXIT(static_cast<void>(Result<int>::Failure(Status::Ok())),
              testing::KilledBySignal(SIGABRT), OkFailure());
  EXPECT_EXIT(static_cast<void>(Result<Status>::Failure(Status::Ok())),
              testing::KilledBySignal(SIGABRT), OkFailure());
}

}  // namespace
