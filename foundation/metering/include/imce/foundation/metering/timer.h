// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/utilities/timer.h
/**
 * @file
 * @brief A timer that accumulates intervals measured on a Clock.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_TIMER_H_
#define IMCE_FOUNDATION_METERING_TIMER_H_

#include <cstdint>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"

namespace imce {

/**
 * @brief Whether a timer has no interval yet, is timing one, or is stopped.
 * @ingroup imce_foundation
 */
enum class TimerState : std::uint8_t {
  kEmpty,    ///< No interval started since construction or Reset().
  kRunning,  ///< Timing an interval.
  kStopped,  ///< Stopped after at least one interval.
};

/**
 * @brief Accumulates intervals between Start() and Stop() on a Clock: the
 *   last, the total and the average interval and their number.
 *
 * Every arithmetic step is checked: a step that would overflow fails with
 * kOverflow and leaves the timer unchanged. The clock must outlive the
 * timer.
 * @note One timer is used by one thread at a time.
 * @ingroup imce_foundation
 */
class Timer {
 public:
  /**
   * @brief An empty timer on `clock`.
   * @param[in] clock The clock; the steady clock of the process by
   *   default. It must outlive the timer.
   * @ingroup imce_foundation
   */
  explicit Timer(const Clock& clock = SteadyClock()) noexcept
      : clock_(&clock) {}

  /**
   * @brief The state.
   * @return Empty, running or stopped.
   * @ingroup imce_foundation
   */
  [[nodiscard]] TimerState state() const noexcept { return state_; }

  /**
   * @brief The number of completed intervals.
   * @return The count since construction or Reset().
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::int64_t sample_count() const noexcept {
    return sample_count_;
  }

  /**
   * @brief Starts an interval at the clock's time now.
   * @return OK, or kInvalidState when an interval is already running.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status Start() noexcept;

  /**
   * @brief Ends the running interval and adds it to the total.
   * @return The interval; kInvalidState when none is running; kOverflow
   *   when the interval, the total or the count would overflow (the timer
   *   then keeps running, unchanged).
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Stop() noexcept;

  /**
   * @brief The total of the completed intervals plus, while running, the
   *   running one so far.
   * @return The total, or kOverflow when it does not fit Nanoseconds.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Elapsed() const noexcept;

  /**
   * @brief The last completed interval.
   * @return The interval, or kInvalidState when none has completed.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Last() const noexcept;

  /**
   * @brief The average of the completed intervals, rounded toward zero.
   * @return The average, or kInvalidState when none has completed.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<Nanoseconds> Average() const noexcept;

  /**
   * @brief Returns to the empty state, discarding every interval.
   * @ingroup imce_foundation
   */
  void Reset() noexcept;

 private:
  const Clock* clock_;
  TimerState state_ = TimerState::kEmpty;
  Nanoseconds start_time_{};
  Nanoseconds total_{};
  Nanoseconds last_{};
  std::int64_t sample_count_ = 0;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_TIMER_H_
