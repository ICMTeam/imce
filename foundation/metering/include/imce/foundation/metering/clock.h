// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Monotonic clocks: the steady clock of the process and a manual
 *   clock that tests move by hand, and time budgets measured on either.
 *
 * Everything that measures time in IMCE reads it from a Clock, so a test
 * replaces the steady clock by a ManualClock and drives timers and budgets
 * deterministically. Times are 64-bit counts of nanoseconds from an epoch
 * of the clock; only differences of times of one clock are meaningful.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_CLOCK_H_
#define IMCE_FOUNDATION_METERING_CLOCK_H_

#include <atomic>
#include <chrono>
#include <cstdint>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A duration or a time since a clock's epoch, in nanoseconds.
 * @ingroup imce_foundation
 */
using Nanoseconds = std::chrono::duration<std::int64_t, std::nano>;

/**
 * @brief A monotonic clock: Now() never decreases.
 * @note Now() may be called concurrently.
 * @ingroup imce_foundation
 */
class Clock {
 public:
  /**
   * @brief Destroys the clock.
   * @ingroup imce_foundation
   */
  virtual ~Clock();

  /**
   * @brief The current time.
   * @return Nanoseconds since the clock's epoch, never less than an
   *   earlier result of the same clock.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Nanoseconds Now() const noexcept = 0;

 protected:
  /**
   * @brief Constructs the clock.
   * @ingroup imce_foundation
   */
  Clock() noexcept = default;
  /**
   * @brief Copies the clock.
   * @ingroup imce_foundation
   */
  Clock(const Clock&) noexcept = default;
  /**
   * @brief Copies the clock.
   * @return This clock.
   * @ingroup imce_foundation
   */
  Clock& operator=(const Clock&) noexcept = default;
  /**
   * @brief Moves the clock.
   * @ingroup imce_foundation
   */
  Clock(Clock&&) noexcept = default;
  /**
   * @brief Moves the clock.
   * @return This clock.
   * @ingroup imce_foundation
   */
  Clock& operator=(Clock&&) noexcept = default;
};

/**
 * @brief The steady clock of the process (std::chrono::steady_clock).
 * @return A clock that lives as long as the program.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] const Clock& SteadyClock() noexcept;

/**
 * @brief A clock that stands still until it is advanced: the controlled
 *   clock of tests.
 *
 * Its time starts where it is constructed and only moves forward, by
 * Advance(), so it is a monotonic Clock.
 * @note Now() and Advance() may be called concurrently.
 * @ingroup imce_foundation
 */
class ManualClock final : public Clock {
 public:
  /**
   * @brief A clock at time `start`.
   * @param[in] start The initial time.
   * @ingroup imce_foundation
   */
  explicit ManualClock(Nanoseconds start = Nanoseconds::zero()) noexcept
      : now_(start.count()) {}

  ManualClock(const ManualClock&) = delete;
  ManualClock& operator=(const ManualClock&) = delete;
  ManualClock(ManualClock&&) = delete;
  ManualClock& operator=(ManualClock&&) = delete;
  /**
   * @brief Destroys the clock.
   * @ingroup imce_foundation
   */
  ~ManualClock() override = default;

  /**
   * @brief The current time.
   * @return The time set by construction and Advance().
   * @ingroup imce_foundation
   */
  [[nodiscard]] Nanoseconds Now() const noexcept override;

  /**
   * @brief Moves the time forward by `step`.
   * @param[in] step How far; zero leaves the time as it is.
   * @return OK; kInvalidArgument for a negative step; kOverflow when the
   *   time would pass the largest Nanoseconds. The time is unchanged on
   *   failure.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status Advance(Nanoseconds step) noexcept;

 private:
  std::atomic<std::int64_t> now_;
};

/**
 * @brief A limit on the wall time of some work, measured on a Clock from
 *   the moment the budget is made.
 *
 * Elapsed time is the clock's time now minus the start; the budget is
 * exhausted once that reaches the limit (a limit of zero is exhausted at
 * once). The clock must outlive the budget.
 * @note Const member functions may be called concurrently.
 * @ingroup imce_foundation
 */
class TimeBudget {
 public:
  /**
   * @brief Starts a budget of `limit` on `clock` now.
   * @param[in] clock The clock; it must outlive the budget.
   * @param[in] limit The limit; must not be negative (checked by an
   *   assertion; MakeTimeBudget() checks it as a failure).
   * @ingroup imce_foundation
   */
  TimeBudget(const Clock& clock, Nanoseconds limit) noexcept;

  /**
   * @brief The limit.
   * @return The limit the budget was made with.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Nanoseconds limit() const noexcept { return limit_; }

  /**
   * @brief The time of the clock when the budget was made.
   * @return The start.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Nanoseconds start() const noexcept { return start_; }

  /**
   * @brief The time spent since the start.
   * @return The clock's time now minus the start, or kOverflow when that
   *   difference does not fit Nanoseconds.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Elapsed() const noexcept;

  /**
   * @brief The time left: the limit minus the elapsed time, and zero once
   *   the budget is exhausted.
   * @return The time left, or the failure of Elapsed().
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Remaining() const noexcept;

  /**
   * @brief Whether the elapsed time has reached the limit.
   * @return True once exhausted; also true when Elapsed() fails, as the
   *   elapsed time is then beyond any limit.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool Exhausted() const noexcept;

 private:
  const Clock* clock_;
  Nanoseconds start_;
  Nanoseconds limit_;
};

/**
 * @brief Starts a time budget, checking its limit.
 * @param[in] clock The clock; it must outlive the budget.
 * @param[in] limit The limit.
 * @return The budget, or kInvalidArgument for a negative limit.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<TimeBudget> MakeTimeBudget(const Clock& clock,
                                                Nanoseconds limit) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_CLOCK_H_
