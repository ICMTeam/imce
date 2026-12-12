// SPDX-License-Identifier: Apache-2.0
// Tests of the named assertions (CTX-F-CORE): the report format and the
// evaluation rules stated in imce/foundation/core/assert.h.
#include "imce/foundation/core/assert.h"

#include <gtest/gtest.h>

#include <string_view>

namespace {

int counter = 0;

bool Count(bool value) {
  ++counter;
  return value;
}

const char* CountedMessage() {
  ++counter;
  return "message";
}

TEST(Assert, PassingAssertionEvaluatesItsConditionOnceAndNotItsMessage) {
  counter = 0;
  IMCE_ASSERT(Count(true));
  EXPECT_EQ(counter, 1);
  counter = 0;
  IMCE_ASSERT_MESSAGE(Count(true), CountedMessage());
  EXPECT_EQ(counter, 1);
}

TEST(AssertDeathTest, FailingAssertionReportsExpressionAndLocation) {
  EXPECT_DEATH(IMCE_ASSERT(1 + 1 == 3),
               "IMCE assertion failed: 1 \\+ 1 == 3 at .*assert_test\\.cc:"
               "[0-9]+");
}

TEST(AssertDeathTest, FailingAssertionAppendsTheMessage) {
  EXPECT_DEATH(IMCE_ASSERT_MESSAGE(false, std::string_view("why")),
               "IMCE assertion failed: false at .*assert_test\\.cc:[0-9]+: "
               "why");
}

TEST(AssertDeathTest, NullExpressionAndFileArePlaceholders) {
  EXPECT_DEATH(imce::AssertionFailure(nullptr, nullptr, 7),
               "IMCE assertion failed: <unknown expression> at "
               "<unknown file>:7");
}

TEST(Assert, DebugAssertionFollowsNdebug) {
  counter = 0;
  IMCE_DEBUG_ASSERT(Count(true));
  IMCE_DEBUG_ASSERT_MESSAGE(Count(true), CountedMessage());
#ifdef NDEBUG
  EXPECT_EQ(counter, 0);
#else
  EXPECT_EQ(counter, 2);
#endif
}

#ifdef NDEBUG
TEST(Assert, FailingDebugAssertionIsNotEvaluatedWithNdebug) {
  counter = 0;
  IMCE_DEBUG_ASSERT(Count(false));
  IMCE_DEBUG_ASSERT_MESSAGE(Count(false), CountedMessage());
  EXPECT_EQ(counter, 0);
}
#else
TEST(AssertDeathTest, FailingDebugAssertionAbortsWithoutNdebug) {
  EXPECT_DEATH(IMCE_DEBUG_ASSERT(Count(false)),
               "IMCE assertion failed: Count\\(false\\) at .*:[0-9]+");
  EXPECT_DEATH(IMCE_DEBUG_ASSERT_MESSAGE(false, "debug"),
               "IMCE assertion failed: false at .*:[0-9]+: debug");
}
#endif

}  // namespace
