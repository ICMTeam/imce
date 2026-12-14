// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:src/utilities/timer.cc
#include "imce/foundation/metering/timer.h"

#include <cstdint>
#include <limits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/clock.h"

namespace imce {
namespace internal_foundation_metering_timer {
namespace {

Result<Nanoseconds> Add(Nanoseconds a, Nanoseconds b) noexcept {
  const Result<std::int64_t> sum = CheckedAdd(a.count(), b.count());
  if (!sum.ok()) {
    return Status(ErrorCode::kOverflow, "the timer duration overflows");
  }
  return Nanoseconds(*sum);
}

// The interval from `start` to `stop`; the clock is monotonic, so it is not
// negative.
Result<Nanoseconds> Interval(Nanoseconds start, Nanoseconds stop) noexcept {
  const std::int64_t left = stop.count();
  const std::int64_t right = start.count();
  constexpr std::int64_t kMinimum = std::numeric_limits<std::int64_t>::min();
  constexpr std::int64_t kMaximum = std::numeric_limits<std::int64_t>::max();
  if ((right < 0 && left > kMaximum + right) ||
      (right > 0 && left < kMinimum + right)) {
    return Status(ErrorCode::kOverflow, "the timer interval overflows");
  }
  return Nanoseconds(left - right);
}

}  // namespace
}  // namespace internal_foundation_metering_timer

Status Timer::Start() noexcept {
  if (state_ == TimerState::kRunning) {
    return Status(ErrorCode::kInvalidState, "the timer is already running");
  }
  start_time_ = clock_->Now();
  state_ = TimerState::kRunning;
  return Status::Ok();
}

Result<Nanoseconds> Timer::Stop() noexcept {
  if (state_ != TimerState::kRunning) {
    return Status(ErrorCode::kInvalidState, "the timer is not running");
  }
  const Result<Nanoseconds> interval =
      internal_foundation_metering_timer::Interval(start_time_, clock_->Now());
  if (!interval.ok()) {
    return interval.status();
  }
  const Result<Nanoseconds> total =
      internal_foundation_metering_timer::Add(total_, *interval);
  if (!total.ok()) {
    return total.status();
  }
  const Result<std::int64_t> count = CheckedAdd(sample_count_, std::int64_t{1});
  if (!count.ok()) {
    return Status(ErrorCode::kOverflow, "the timer sample count overflows");
  }
  last_ = *interval;
  total_ = *total;
  sample_count_ = *count;
  state_ = TimerState::kStopped;
  return last_;
}

Result<Nanoseconds> Timer::Elapsed() const noexcept {
  if (state_ != TimerState::kRunning) {
    return total_;
  }
  const Result<Nanoseconds> interval =
      internal_foundation_metering_timer::Interval(start_time_, clock_->Now());
  if (!interval.ok()) {
    return interval.status();
  }
  return internal_foundation_metering_timer::Add(total_, *interval);
}

Result<Nanoseconds> Timer::Last() const noexcept {
  if (sample_count_ == 0) {
    return Status(ErrorCode::kInvalidState,
                  "the timer has no completed interval");
  }
  return last_;
}

Result<Nanoseconds> Timer::Average() const noexcept {
  if (sample_count_ == 0) {
    return Status(ErrorCode::kInvalidState,
                  "the timer has no completed interval");
  }
  return Nanoseconds(total_.count() / sample_count_);
}

void Timer::Reset() noexcept {
  state_ = TimerState::kEmpty;
  start_time_ = Nanoseconds::zero();
  total_ = Nanoseconds::zero();
  last_ = Nanoseconds::zero();
  sample_count_ = 0;
}

}  // namespace imce
