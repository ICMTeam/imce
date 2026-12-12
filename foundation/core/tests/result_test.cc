// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/core/status_result_test.cc
// Tests of Result<T> (CTX-F-CORE A1): every accessor on success, and every
// misuse that imce/foundation/core/result.h documents as aborting.
#include "imce/foundation/core/result.h"

#include <gtest/gtest.h>

#include <csignal>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/status.h"

// A value type whose namespace deletes unary operator& for its Result:
// argument-dependent lookup finds it for any `&result`, so Result must not
// take its own address with the built-in operator.
namespace internal_result_test_adl {
struct Payload {
  int value = 0;
};
// The deleted overload is what the test is about.
// NOLINTNEXTLINE(google-runtime-operator)
void operator&(imce::Result<Payload>& result) = delete;
}  // namespace internal_result_test_adl

namespace {

using imce::ErrorCode;
using imce::Result;
using imce::Status;

using MoveOnly = Result<std::unique_ptr<int>>;
static_assert(!std::is_copy_constructible_v<MoveOnly>);
static_assert(!std::is_copy_assignable_v<MoveOnly>);
static_assert(std::is_nothrow_move_constructible_v<MoveOnly>);
static_assert(std::is_nothrow_move_assignable_v<MoveOnly>);

// No Result operation throws (result.h): a Result is copyable exactly when
// copying the value cannot throw, and every operation is noexcept.
using Shared = Result<std::shared_ptr<int>>;
static_assert(std::is_nothrow_copy_constructible_v<Shared>);
static_assert(std::is_nothrow_copy_assignable_v<Shared>);
static_assert(std::is_nothrow_copy_constructible_v<Result<int>>);
static_assert(
    std::is_nothrow_constructible_v<Shared, const std::shared_ptr<int>&>);
static_assert(!std::is_copy_constructible_v<Result<std::string>>);
static_assert(!std::is_copy_assignable_v<Result<std::string>>);
static_assert(
    !std::is_constructible_v<Result<std::string>, const std::string&>);
static_assert(std::is_nothrow_move_constructible_v<Result<std::string>>);
static_assert(std::is_nothrow_move_assignable_v<Result<std::string>>);
static_assert(
    std::is_nothrow_constructible_v<Result<std::string>, std::string>);
static_assert(std::is_nothrow_constructible_v<Result<int>, Status>);

// The constraint of Result rejects a type whose move can throw, and
// references and void.
struct ThrowingMove {
  ThrowingMove() = default;
  ThrowingMove(const ThrowingMove&) = default;
  // A move that may throw is what the test is about.
  // NOLINTNEXTLINE(performance-noexcept-move-constructor)
  ThrowingMove(ThrowingMove&& /*other*/) noexcept(false) {}
  ThrowingMove& operator=(const ThrowingMove&) = default;
  // The same for move assignment.
  // NOLINTNEXTLINE(performance-noexcept-move-constructor)
  ThrowingMove& operator=(ThrowingMove&& /*other*/) noexcept(false) {
    return *this;
  }
  ~ThrowingMove() = default;
};

template <typename T>
concept Holdable = requires { typename Result<T>; };

static_assert(!imce::ResultValue<ThrowingMove>);
static_assert(!Holdable<ThrowingMove>);
static_assert(!Holdable<int&>);
static_assert(!Holdable<void>);
static_assert(!Holdable<const int>);
static_assert(!Holdable<volatile int>);
static_assert(!Holdable<std::nullopt_t>);
static_assert(!Holdable<std::in_place_t>);

// A const object whose const-qualified assignment does not throw is still
// refused: the constraint excludes const types outright.
struct ConstAssignable {
  ConstAssignable() = default;
  ConstAssignable(const ConstAssignable&) = default;
  ConstAssignable(ConstAssignable&&) = default;
  ConstAssignable& operator=(const ConstAssignable&) = default;
  ConstAssignable& operator=(ConstAssignable&&) = default;
  // A const-qualified assignment is what the test is about.
  // NOLINTNEXTLINE(misc-unconventional-assign-operator)
  const ConstAssignable& operator=(
      const ConstAssignable& /*other*/) const noexcept {
    return *this;
  }
  ~ConstAssignable() = default;
};
static_assert(std::is_nothrow_move_assignable_v<const ConstAssignable>);
static_assert(!Holdable<const ConstAssignable>);

// Every accessor is noexcept: misuse aborts, nothing throws.
static_assert(noexcept(std::declval<Result<int>&>().ok()));
static_assert(noexcept(std::declval<Result<int>&>().status()));
static_assert(noexcept(std::declval<Result<int>&>().value()));
static_assert(noexcept(std::declval<const Result<int>&>().value()));
static_assert(noexcept(std::declval<Result<int>&&>().value()));
static_assert(noexcept(*std::declval<Result<int>&>()));
static_assert(noexcept(*std::declval<const Result<int>&>()));
static_assert(noexcept(*std::declval<Result<int>&&>()));
static_assert(noexcept(std::declval<Result<int>&>().operator->()));
static_assert(noexcept(std::declval<const Result<int>&>().operator->()));
static_assert(noexcept(Result<int>::Failure(Status(ErrorCode::kIo))));
static_assert(Holdable<int>);
static_assert(Holdable<std::string>);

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
  Shared success(std::make_shared<int>(5));
  const Shared success_copy(success);
  success = Shared(std::make_shared<int>(6));
  ASSERT_TRUE(success_copy.ok());
  EXPECT_EQ(**success_copy, 5);
  EXPECT_EQ(**success, 6);
  Shared failure{Status(ErrorCode::kIo, "lost")};
  const Shared failure_copy(failure);
  failure = Shared(std::make_shared<int>(7));
  ASSERT_FALSE(failure_copy.ok());
  EXPECT_EQ(failure_copy.status().code(), ErrorCode::kIo);
  EXPECT_EQ(failure_copy.status().message(), "lost");
  EXPECT_EQ(**failure, 7);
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
  const auto value = std::make_shared<int>(9);
  const Shared result(value);
  EXPECT_EQ(*result, value);
  EXPECT_EQ(value.use_count(), 2);
}

Result<std::string> ReturnsALocal() {
  std::string local = "moved";
  return local;  // Moved, though Result<std::string> cannot copy it.
}

TEST(Result, ALocalReturnedByNameIsMoved) {
  const Result<std::string> result = ReturnsALocal();
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(*result, "moved");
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

// Moving a failed Result copies its Status: the source stays failed with
// the same diagnostics, and reading it still reports them.
TEST(Result, MovingAFailureKeepsTheSourceFailed) {
  Result<int> source{Status(ErrorCode::kIo, "lost", "disk", 4)};
  // Read through a reference: the moved-from state of a failure is
  // specified (result.h).
  const Result<int>& moved_from = source;
  const Result<int> constructed(std::move(source));
  Result<int> assigned(0);
  // A second move from the same failure is part of the test.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  assigned = std::move(source);
  const Result<int>* const results[] = {&moved_from, &constructed, &assigned};
  for (const Result<int>* result : results) {
    EXPECT_FALSE(result->ok());
    EXPECT_EQ(result->status().code(), ErrorCode::kIo);
    EXPECT_EQ(result->status().message(), "lost");
    EXPECT_EQ(result->status().provider(), "disk");
    EXPECT_EQ(result->status().native_code(), 4);
  }
  EXPECT_EXIT(static_cast<void>(moved_from.value()),
              testing::KilledBySignal(SIGABRT), MissingValue("lost"));
}

TEST(Result, MoveAssignmentIgnoresAnOverloadedAddressOf) {
  using Probe = Result<internal_result_test_adl::Payload>;
  Probe target(internal_result_test_adl::Payload{1});
  Probe source(internal_result_test_adl::Payload{2});
  target = std::move(source);
  ASSERT_TRUE(target.ok());
  EXPECT_EQ(target->value, 2);
  Probe failure{Status(ErrorCode::kIo)};
  target = std::move(failure);
  EXPECT_EQ(target.status().code(), ErrorCode::kIo);
}

TEST(Result, SelfMoveAssignmentChangesNothing) {
  Result<std::string> failure{Status(ErrorCode::kShape, "rank")};
  Result<std::string>& failure_alias = failure;
  failure = std::move(failure_alias);
  ASSERT_FALSE(failure.ok());
  EXPECT_EQ(failure.status().message(), "rank");
  Result<std::string> success(std::string("kept"));
  Result<std::string>& success_alias = success;
  success = std::move(success_alias);
  ASSERT_TRUE(success.ok());
  EXPECT_EQ(*success, "kept");
}

TEST(ResultDeathTest, FailureWithoutMessageReportsTheCodeName) {
  const Result<int> failure{Status(ErrorCode::kEndOfFile)};
  EXPECT_EXIT(static_cast<void>(failure.value()),
              testing::KilledBySignal(SIGABRT), MissingValue("end-of-file"));
}

// `expression` is the asserted condition of the constructor (`!status_.ok()`)
// or of Failure() (`!status.ok()`).
std::string OkFailure(std::string_view expression) {
  return Report(expression, R"(result\.h)",
                "a failed Result requires a non-OK Status");
}

TEST(ResultDeathTest, ConstructionFromAnOkStatusAborts) {
  EXPECT_EXIT(static_cast<void>(Result<int>(Status::Ok())),
              testing::KilledBySignal(SIGABRT),
              OkFailure(R"(!status_\.ok\(\))"));
}

TEST(ResultDeathTest, FailureFromAnOkStatusAborts) {
  EXPECT_EXIT(static_cast<void>(Result<int>::Failure(Status::Ok())),
              testing::KilledBySignal(SIGABRT),
              OkFailure(R"(!status\.ok\(\))"));
  EXPECT_EXIT(static_cast<void>(Result<Status>::Failure(Status::Ok())),
              testing::KilledBySignal(SIGABRT),
              OkFailure(R"(!status\.ok\(\))"));
}

}  // namespace
