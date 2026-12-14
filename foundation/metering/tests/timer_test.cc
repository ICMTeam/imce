// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/utilities/timer_test.cc
// The timer on a manual clock (CTX-F-METERING A1): every interval is set by
// the test, so the expected values are exact.
#include "imce/foundation/metering/timer.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"

namespace imce {
namespace {

using std::chrono_literals::operator""ns;

static_assert(noexcept(std::declval<Timer&>().Start()));
static_assert(noexcept(std::declval<Timer&>().Stop()));
static_assert(noexcept(std::declval<const Timer&>().Elapsed()));
static_assert(noexcept(std::declval<const Timer&>().Last()));
static_assert(noexcept(std::declval<const Timer&>().Average()));
static_assert(noexcept(std::declval<Timer&>().Reset()));

TEST(Timer, InitialAndInvalidStates) {
  const ManualClock clock;
  Timer timer(clock);
  EXPECT_EQ(timer.state(), TimerState::kEmpty);
  EXPECT_EQ(timer.sample_count(), 0);
  EXPECT_EQ(*timer.Elapsed(), 0ns);
  EXPECT_EQ(timer.Last().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(timer.Average().status().code(), ErrorCode::kInvalidState);
  EXPECT_EQ(timer.Stop().status().code(), ErrorCode::kInvalidState);
}

// Intervals of 30 ns and 45 ns with a pause of 1000 ns between them.
TEST(Timer, SamplesAndArithmetic) {
  ManualClock clock(7ns);
  Timer timer(clock);
  ASSERT_TRUE(timer.Start().ok());
  EXPECT_EQ(timer.state(), TimerState::kRunning);
  EXPECT_EQ(timer.Start().code(), ErrorCode::kInvalidState);
  ASSERT_TRUE(clock.Advance(10ns).ok());
  EXPECT_EQ(*timer.Elapsed(), 10ns);
  ASSERT_TRUE(clock.Advance(20ns).ok());
  const Result<Nanoseconds> first = timer.Stop();
  ASSERT_TRUE(first.ok());
  EXPECT_EQ(*first, 30ns);
  EXPECT_EQ(timer.state(), TimerState::kStopped);
  EXPECT_EQ(timer.sample_count(), 1);
  EXPECT_EQ(*timer.Last(), 30ns);
  EXPECT_EQ(*timer.Average(), 30ns);
  EXPECT_EQ(*timer.Elapsed(), 30ns);

  // Time while stopped is not counted.
  ASSERT_TRUE(clock.Advance(1000ns).ok());
  EXPECT_EQ(*timer.Elapsed(), 30ns);
  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(45ns).ok());
  EXPECT_EQ(*timer.Elapsed(), 75ns);
  const Result<Nanoseconds> second = timer.Stop();
  ASSERT_TRUE(second.ok());
  EXPECT_EQ(*second, 45ns);
  EXPECT_EQ(timer.sample_count(), 2);
  EXPECT_EQ(*timer.Last(), 45ns);
  EXPECT_EQ(*timer.Elapsed(), 75ns);
  // 75 / 2 rounded toward zero.
  EXPECT_EQ(*timer.Average(), 37ns);
  EXPECT_EQ(timer.Stop().status().code(), ErrorCode::kInvalidState);
}

TEST(Timer, ZeroIntervals) {
  const ManualClock clock(5ns);
  Timer timer(clock);
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(timer.Start().ok());
    EXPECT_EQ(*timer.Stop(), 0ns);
  }
  EXPECT_EQ(timer.sample_count(), 3);
  EXPECT_EQ(*timer.Average(), 0ns);
}

TEST(Timer, ResetFromEveryState) {
  ManualClock clock;
  Timer timer(clock);
  timer.Reset();
  EXPECT_EQ(timer.state(), TimerState::kEmpty);

  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(5ns).ok());
  timer.Reset();
  EXPECT_EQ(timer.state(), TimerState::kEmpty);
  EXPECT_EQ(timer.sample_count(), 0);
  EXPECT_EQ(*timer.Elapsed(), 0ns);
  EXPECT_FALSE(timer.Last().ok());

  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(5ns).ok());
  ASSERT_TRUE(timer.Stop().ok());
  timer.Reset();
  EXPECT_EQ(timer.state(), TimerState::kEmpty);
  EXPECT_EQ(timer.sample_count(), 0);
  EXPECT_EQ(*timer.Elapsed(), 0ns);
  EXPECT_FALSE(timer.Average().ok());
}

// An interval of more than 2^63 - 1 ns does not fit: on a clock from the
// smallest time, Elapsed and Stop report kOverflow, and the timer keeps
// running, unchanged, so that they still do after the clock advances
// again; Reset() recovers.
TEST(Timer, IntervalOverflow) {
  constexpr std::int64_t kMinimum = std::numeric_limits<std::int64_t>::min();
  constexpr std::int64_t kMaximum = std::numeric_limits<std::int64_t>::max();
  ManualClock clock{Nanoseconds(kMinimum)};
  Timer timer(clock);
  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(Nanoseconds(kMaximum)).ok());
  EXPECT_EQ(*timer.Elapsed(), Nanoseconds(kMaximum));
  ASSERT_TRUE(clock.Advance(1ns).ok());
  EXPECT_EQ(timer.Elapsed().status().code(), ErrorCode::kOverflow);
  for (const Nanoseconds step : {0ns, 1000ns}) {
    ASSERT_TRUE(clock.Advance(step).ok());
    EXPECT_EQ(timer.Stop().status().code(), ErrorCode::kOverflow);
    EXPECT_EQ(timer.Elapsed().status().code(), ErrorCode::kOverflow);
    EXPECT_EQ(timer.state(), TimerState::kRunning);
    EXPECT_EQ(timer.sample_count(), 0);
    EXPECT_FALSE(timer.Last().ok());
  }
  timer.Reset();
  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(7ns).ok());
  EXPECT_EQ(*timer.Stop(), 7ns);
  EXPECT_EQ(timer.sample_count(), 1);
}

// A total that passes the largest duration: on a clock from the smallest
// time, a first interval of 2^62 + 5 ns is kept; a second of 2^62 - 6 ns
// makes the total exactly 2^63 - 1 ns, and 1 ns or 1001 ns more does not
// fit, so Stop() fails and leaves the timer running with its first sample
// (last, total and average all 2^62 + 5 ns); Reset() recovers.
TEST(Timer, TotalOverflow) {
  constexpr Nanoseconds kFirst((std::int64_t{1} << 62) + 5);
  ManualClock clock{Nanoseconds(std::numeric_limits<std::int64_t>::min())};
  Timer timer(clock);
  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(kFirst).ok());
  ASSERT_EQ(*timer.Stop(), kFirst);
  ASSERT_TRUE(timer.Start().ok());
  // 2^62 - 6 more reaches the largest total exactly.
  ASSERT_TRUE(clock.Advance(Nanoseconds((std::int64_t{1} << 62) - 6)).ok());
  EXPECT_EQ(*timer.Elapsed(),
            Nanoseconds(std::numeric_limits<std::int64_t>::max()));
  for (const Nanoseconds step : {1ns, 1000ns}) {
    ASSERT_TRUE(clock.Advance(step).ok());
    EXPECT_EQ(timer.Elapsed().status().code(), ErrorCode::kOverflow);
    EXPECT_EQ(timer.Stop().status().code(), ErrorCode::kOverflow);
    EXPECT_EQ(timer.state(), TimerState::kRunning);
    EXPECT_EQ(timer.sample_count(), 1);
    EXPECT_EQ(*timer.Last(), kFirst);
    EXPECT_EQ(*timer.Average(), kFirst);
  }
  timer.Reset();
  EXPECT_EQ(*timer.Elapsed(), 0ns);
  ASSERT_TRUE(timer.Start().ok());
  ASSERT_TRUE(clock.Advance(3ns).ok());
  EXPECT_EQ(*timer.Stop(), 3ns);
  EXPECT_EQ(*timer.Elapsed(), 3ns);
}

// The default clock is the steady clock.
TEST(Timer, OnTheSteadyClock) {
  Timer timer;
  ASSERT_TRUE(timer.Start().ok());
  const Result<Nanoseconds> interval = timer.Stop();
  ASSERT_TRUE(interval.ok());
  EXPECT_GE(*interval, 0ns);
}

}  // namespace
}  // namespace imce
