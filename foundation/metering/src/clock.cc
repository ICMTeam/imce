// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/metering/clock.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

namespace imce {
namespace internal_foundation_metering_clock {
namespace {

class SteadyClockImpl final : public Clock {
 public:
  [[nodiscard]] Nanoseconds Now() const noexcept override {
    return std::chrono::duration_cast<Nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
  }
};

// a - b of two times, or kOverflow.
Result<Nanoseconds> Difference(Nanoseconds a, Nanoseconds b) noexcept {
  const std::int64_t left = a.count();
  const std::int64_t right = b.count();
  constexpr std::int64_t kMinimum = std::numeric_limits<std::int64_t>::min();
  constexpr std::int64_t kMaximum = std::numeric_limits<std::int64_t>::max();
  if ((right < 0 && left > kMaximum + right) ||
      (right > 0 && left < kMinimum + right)) {
    return Status(ErrorCode::kOverflow, "the time difference overflows");
  }
  return Nanoseconds(left - right);
}

}  // namespace
}  // namespace internal_foundation_metering_clock

Clock::~Clock() = default;

const Clock& SteadyClock() noexcept {
  static const internal_foundation_metering_clock::SteadyClockImpl clock;
  return clock;
}

Nanoseconds ManualClock::Now() const noexcept {
  return Nanoseconds(now_.load(std::memory_order_acquire));
}

Status ManualClock::Advance(Nanoseconds step) noexcept {
  if (step < Nanoseconds::zero()) {
    return Status(ErrorCode::kInvalidArgument,
                  "a manual clock only moves forward");
  }
  std::int64_t now = now_.load(std::memory_order_acquire);
  while (true) {
    const Result<std::int64_t> next = CheckedAdd(now, step.count());
    if (!next.ok()) {
      return Status(ErrorCode::kOverflow,
                    "the manual clock would pass the largest time");
    }
    if (now_.compare_exchange_weak(now, *next, std::memory_order_acq_rel,
                                   std::memory_order_acquire)) {
      return Status::Ok();
    }
  }
}

TimeBudget::TimeBudget(const Clock& clock, Nanoseconds limit) noexcept
    : clock_(&clock), start_(clock.Now()), limit_(limit) {
  IMCE_ASSERT_MESSAGE(limit >= Nanoseconds::zero(),
                      "a time budget needs a limit of at least zero");
}

Result<Nanoseconds> TimeBudget::Elapsed() const noexcept {
  return internal_foundation_metering_clock::Difference(clock_->Now(), start_);
}

Result<Nanoseconds> TimeBudget::Remaining() const noexcept {
  const Result<Nanoseconds> elapsed = Elapsed();
  if (!elapsed.ok()) {
    return elapsed.status();
  }
  // Both are at least zero, so the difference cannot overflow.
  return *elapsed >= limit_ ? Nanoseconds::zero() : limit_ - *elapsed;
}

bool TimeBudget::Exhausted() const noexcept {
  const Result<Nanoseconds> elapsed = Elapsed();
  return !elapsed.ok() || *elapsed >= limit_;
}

Result<TimeBudget> MakeTimeBudget(const Clock& clock,
                                  Nanoseconds limit) noexcept {
  if (limit < Nanoseconds::zero()) {
    return Status(ErrorCode::kInvalidArgument,
                  "a time budget needs a limit of at least zero");
  }
  return TimeBudget(clock, limit);
}

}  // namespace imce
