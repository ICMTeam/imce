// SPDX-License-Identifier: Apache-2.0
// The manual clock and time budgets driven by it (CTX-F-METERING A1): every
// expected value follows from the steps the test makes, independently of
// the code; the steady clock only has to be monotonic.
#include "imce/foundation/metering/clock.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/work.h"

namespace imce {
namespace {

using std::chrono_literals::operator""ns;

constexpr Nanoseconds kLargest(std::numeric_limits<std::int64_t>::max());

static_assert(!std::is_copy_constructible_v<ManualClock>);
static_assert(noexcept(std::declval<const Clock&>().Now()));

TEST(ManualClock, StandsStillUntilAdvanced) {
  ManualClock clock(100ns);
  EXPECT_EQ(clock.Now(), 100ns);
  EXPECT_EQ(clock.Now(), 100ns);
  ASSERT_TRUE(clock.Advance(25ns).ok());
  EXPECT_EQ(clock.Now(), 125ns);
  ASSERT_TRUE(clock.Advance(0ns).ok());
  EXPECT_EQ(clock.Now(), 125ns);
  const ManualClock origin;
  EXPECT_EQ(origin.Now(), 0ns);
}

TEST(ManualClock, RefusesBackwardStepsAndOverflow) {
  ManualClock clock(kLargest - 10ns);
  EXPECT_EQ(clock.Advance(-1ns).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(clock.Now(), kLargest - 10ns);
  EXPECT_EQ(clock.Advance(11ns).code(), ErrorCode::kOverflow);
  EXPECT_EQ(clock.Now(), kLargest - 10ns);
  ASSERT_TRUE(clock.Advance(10ns).ok());
  EXPECT_EQ(clock.Now(), kLargest);
  EXPECT_EQ(clock.Advance(1ns).code(), ErrorCode::kOverflow);
}

// Concurrent advances all count: 8 threads of 1000 steps of 3 ns.
TEST(ManualClock, ConcurrentAdvancesAddUp) {
  ManualClock clock;
  {
    std::vector<std::jthread> threads;
    threads.reserve(8);
    for (int t = 0; t < 8; ++t) {
      threads.emplace_back([&clock] {
        for (int i = 0; i < 1000; ++i) {
          static_cast<void>(clock.Advance(3ns));
        }
      });
    }
  }
  EXPECT_EQ(clock.Now(), 24000ns);
}

TEST(SteadyClock, IsMonotonic) {
  const Clock& clock = SteadyClock();
  EXPECT_EQ(&clock, &SteadyClock());
  Nanoseconds previous = clock.Now();
  for (int i = 0; i < 100000; ++i) {
    const Nanoseconds now = clock.Now();
    ASSERT_GE(now, previous);
    previous = now;
  }
}

// A budget of 1000 ns on a manual clock at 5000 ns, advanced in steps.
TEST(TimeBudget, ElapsedRemainingAndExhaustion) {
  ManualClock clock(5000ns);
  const Result<TimeBudget> budget = MakeTimeBudget(clock, 1000ns);
  ASSERT_TRUE(budget.ok());
  EXPECT_EQ(budget->start(), 5000ns);
  EXPECT_EQ(budget->limit(), 1000ns);
  EXPECT_EQ(*budget->Elapsed(), 0ns);
  EXPECT_EQ(*budget->Remaining(), 1000ns);
  EXPECT_FALSE(budget->Exhausted());

  ASSERT_TRUE(clock.Advance(400ns).ok());
  EXPECT_EQ(*budget->Elapsed(), 400ns);
  EXPECT_EQ(*budget->Remaining(), 600ns);
  EXPECT_FALSE(budget->Exhausted());

  ASSERT_TRUE(clock.Advance(599ns).ok());
  EXPECT_EQ(*budget->Elapsed(), 999ns);
  EXPECT_EQ(*budget->Remaining(), 1ns);
  EXPECT_FALSE(budget->Exhausted());

  // Exhausted exactly at the limit, and it stays exhausted.
  ASSERT_TRUE(clock.Advance(1ns).ok());
  EXPECT_EQ(*budget->Elapsed(), 1000ns);
  EXPECT_EQ(*budget->Remaining(), 0ns);
  EXPECT_TRUE(budget->Exhausted());
  ASSERT_TRUE(clock.Advance(123456ns).ok());
  EXPECT_EQ(*budget->Elapsed(), 124456ns);
  EXPECT_EQ(*budget->Remaining(), 0ns);
  EXPECT_TRUE(budget->Exhausted());
}

TEST(TimeBudget, ZeroLimitAndRefusals) {
  ManualClock clock;
  const Result<TimeBudget> zero = MakeTimeBudget(clock, 0ns);
  ASSERT_TRUE(zero.ok());
  EXPECT_TRUE(zero->Exhausted());
  EXPECT_EQ(*zero->Remaining(), 0ns);
  EXPECT_EQ(MakeTimeBudget(clock, -1ns).status().code(),
            ErrorCode::kInvalidArgument);
}

// A clock started at the smallest time and advanced to the largest: an
// elapsed time of 2^63 - 1 ns is exact; past it (at time 0, and at the
// largest time) the elapsed time does not fit, Elapsed and Remaining
// report kOverflow, and the budget counts as exhausted.
TEST(TimeBudget, ElapsedOverflow) {
  ManualClock clock{Nanoseconds(std::numeric_limits<std::int64_t>::min())};
  const Result<TimeBudget> budget = MakeTimeBudget(clock, kLargest);
  ASSERT_TRUE(budget.ok());
  ASSERT_TRUE(clock.Advance(kLargest).ok());
  EXPECT_EQ(*budget->Elapsed(), kLargest);
  EXPECT_EQ(*budget->Remaining(), 0ns);
  EXPECT_TRUE(budget->Exhausted());
  for (const Nanoseconds step : {1ns, kLargest}) {
    ASSERT_TRUE(clock.Advance(step).ok());
    EXPECT_EQ(budget->Elapsed().status().code(), ErrorCode::kOverflow);
    EXPECT_EQ(budget->Remaining().status().code(), ErrorCode::kOverflow);
    EXPECT_TRUE(budget->Exhausted());
  }
  EXPECT_EQ(clock.Now(), kLargest);
}

// A budget on the steady clock with a limit no test run reaches.
TEST(TimeBudget, OnTheSteadyClock) {
  const Result<TimeBudget> budget =
      MakeTimeBudget(SteadyClock(), Nanoseconds(kLargest));
  ASSERT_TRUE(budget.ok());
  EXPECT_FALSE(budget->Exhausted());
  EXPECT_GE(*budget->Elapsed(), 0ns);
}

TEST(AddCount, AddsAndRefusesOverflow) {
  std::uint64_t count = 5;
  ASSERT_TRUE(AddCount(count, 7).ok());
  EXPECT_EQ(count, 12U);
  count = std::numeric_limits<std::uint64_t>::max() - 1U;
  ASSERT_TRUE(AddCount(count, 1).ok());
  EXPECT_EQ(count, std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(AddCount(count, 1).code(), ErrorCode::kOverflow);
  EXPECT_EQ(count, std::numeric_limits<std::uint64_t>::max());
  ASSERT_TRUE(AddCount(count, 0).ok());
}

}  // namespace
}  // namespace imce
