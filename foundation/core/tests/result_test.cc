// SPDX-License-Identifier: Apache-2.0
// Tests of Result<T> (CTX-F-CORE A1): every accessor on success, and every
// misuse that imce/foundation/core/result.h documents as aborting.
#include "imce/foundation/core/result.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/status.h"

namespace {

using imce::ErrorCode;
using imce::Result;
using imce::Status;

struct ThrowingMove {
  ThrowingMove() = default;
  ThrowingMove(const ThrowingMove&) = delete;
  ThrowingMove& operator=(const ThrowingMove&) = delete;
  ThrowingMove(ThrowingMove&& /*other*/) noexcept(false) {}
  ThrowingMove& operator=(ThrowingMove&& /*other*/) noexcept { return *this; }
  ~ThrowingMove() = default;
};

using MoveOnly = Result<std::unique_ptr<int>>;
static_assert(!std::is_copy_constructible_v<MoveOnly>);
static_assert(!std::is_copy_assignable_v<MoveOnly>);
static_assert(std::is_nothrow_move_constructible_v<MoveOnly>);
static_assert(std::is_nothrow_move_assignable_v<MoveOnly>);
static_assert(std::is_copy_constructible_v<Result<std::string>>);
static_assert(!std::is_nothrow_move_constructible_v<Result<ThrowingMove>>);
static_assert(!std::is_nothrow_move_assignable_v<Result<ThrowingMove>>);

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

// Reading a failed Result reports the Status message, or the code name when
// the message is empty, through the single assertion path.
constexpr const char* kMissingWithMessage =
    R"(IMCE assertion failed: ok\(\) at .*result\.h:[0-9]+: no device)";

Result<int> Failed() { return Status(ErrorCode::kUnavailable, "no device"); }

TEST(ResultDeathTest, ValueOfAFailureAborts) {
  Result<int> failure = Failed();
  EXPECT_DEATH(static_cast<void>(failure.value()), kMissingWithMessage);
}

TEST(ResultDeathTest, ConstValueOfAFailureAborts) {
  const Result<int> failure = Failed();
  EXPECT_DEATH(static_cast<void>(failure.value()), kMissingWithMessage);
}

TEST(ResultDeathTest, RvalueValueOfAFailureAborts) {
  EXPECT_DEATH(static_cast<void>(Failed().value()), kMissingWithMessage);
}

TEST(ResultDeathTest, DereferenceOfAFailureAborts) {
  Result<int> failure = Failed();
  const Result<int> constant = Failed();
  EXPECT_DEATH(static_cast<void>(*failure), kMissingWithMessage);
  EXPECT_DEATH(static_cast<void>(*constant), kMissingWithMessage);
  EXPECT_DEATH(static_cast<void>(*Failed()), kMissingWithMessage);
}

TEST(ResultDeathTest, MemberAccessOfAFailureAborts) {
  Result<std::string> failure(Status(ErrorCode::kUnavailable, "no device"));
  const Result<std::string> constant(
      Status(ErrorCode::kUnavailable, "no device"));
  EXPECT_DEATH(static_cast<void>(failure->size()), kMissingWithMessage);
  EXPECT_DEATH(static_cast<void>(constant->size()), kMissingWithMessage);
}

TEST(ResultDeathTest, FailureWithoutMessageReportsTheCodeName) {
  const Result<int> failure{Status(ErrorCode::kEndOfFile)};
  EXPECT_DEATH(static_cast<void>(failure.value()),
               R"(IMCE assertion failed: ok\(\) at .*: end-of-file)");
}

constexpr const char* kOkFailure =
    R"(IMCE assertion failed: .* at .*result\.h:[0-9]+: a failed Result )"
    "requires a non-OK Status";

TEST(ResultDeathTest, ConstructionFromAnOkStatusAborts) {
  EXPECT_DEATH(static_cast<void>(Result<int>(Status::Ok())), kOkFailure);
}

TEST(ResultDeathTest, FailureFromAnOkStatusAborts) {
  EXPECT_DEATH(static_cast<void>(Result<int>::Failure(Status::Ok())),
               kOkFailure);
  EXPECT_DEATH(static_cast<void>(Result<Status>::Failure(Status::Ok())),
               kOkFailure);
}

}  // namespace
