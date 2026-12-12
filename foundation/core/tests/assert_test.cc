// SPDX-License-Identifier: Apache-2.0
// Tests of the named assertions (CTX-F-CORE): the report format and the
// evaluation rules stated in imce/foundation/core/assert.h.
#include "imce/foundation/core/assert.h"

#include <gtest/gtest.h>

#include <csignal>
#include <string>
#include <string_view>

namespace {

int conditions = 0;
int messages = 0;

bool Condition(bool value) {
  ++conditions;
  return value;
}

const char* Message() {
  ++messages;
  return "message";
}

void Reset() {
  conditions = 0;
  messages = 0;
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

TEST(Assert, PassingAssertionEvaluatesItsConditionOnceAndNotItsMessage) {
  Reset();
  IMCE_ASSERT(Condition(true));
  EXPECT_EQ(conditions, 1);
  Reset();
  IMCE_ASSERT_MESSAGE(Condition(true), Message());
  EXPECT_EQ(conditions, 1);
  EXPECT_EQ(messages, 0);
}

TEST(AssertDeathTest, FailingAssertionReportsExpressionAndLocation) {
  EXPECT_EXIT(IMCE_ASSERT(1 + 1 == 3), testing::KilledBySignal(SIGABRT),
              Report(R"(1 \+ 1 == 3)", R"(assert_test\.cc)"));
}

TEST(AssertDeathTest, FailingAssertionAppendsTheMessage) {
  EXPECT_EXIT(IMCE_ASSERT_MESSAGE(false, std::string_view("why")),
              testing::KilledBySignal(SIGABRT),
              Report("false", R"(assert_test\.cc)", "why"));
}

TEST(AssertDeathTest, NullExpressionAndFileArePlaceholders) {
  EXPECT_EXIT(imce::AssertionFailure(nullptr, nullptr, 7),
              testing::KilledBySignal(SIGABRT),
              "^IMCE assertion failed: <unknown expression> at "
              "<unknown file>:7\n$");
}

TEST(Assert, DebugAssertionFollowsNdebug) {
  Reset();
  IMCE_DEBUG_ASSERT(Condition(true));
  IMCE_DEBUG_ASSERT_MESSAGE(Condition(true), Message());
#ifdef NDEBUG
  EXPECT_EQ(conditions, 0);
#else
  EXPECT_EQ(conditions, 2);
#endif
  EXPECT_EQ(messages, 0);
}

#ifdef NDEBUG
TEST(Assert, FailingDebugAssertionIsNotEvaluatedWithNdebug) {
  Reset();
  IMCE_DEBUG_ASSERT(Condition(false));
  IMCE_DEBUG_ASSERT_MESSAGE(Condition(false), Message());
  EXPECT_EQ(conditions, 0);
  EXPECT_EQ(messages, 0);
}
#else
TEST(AssertDeathTest, FailingDebugAssertionAbortsWithoutNdebug) {
  EXPECT_EXIT(IMCE_DEBUG_ASSERT(Condition(false)),
              testing::KilledBySignal(SIGABRT),
              Report(R"(Condition\(false\))", R"(assert_test\.cc)"));
  EXPECT_EXIT(IMCE_DEBUG_ASSERT_MESSAGE(false, "debug"),
              testing::KilledBySignal(SIGABRT),
              Report("false", R"(assert_test\.cc)", "debug"));
}
#endif

}  // namespace
