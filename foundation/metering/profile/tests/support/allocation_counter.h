// SPDX-License-Identifier: Apache-2.0
// Counts the allocations made through the global operator new by the
// calling thread, for the test that a disabled profiler does not allocate.
// The replacement operators are defined in allocation_counter.cc, a
// translation unit of their own, so that no caller sees malloc and free
// paired with operator new and delete.
#ifndef IMCE_FOUNDATION_METERING_PROFILE_TESTS_SUPPORT_ALLOCATION_COUNTER_H_
#define IMCE_FOUNDATION_METERING_PROFILE_TESTS_SUPPORT_ALLOCATION_COUNTER_H_

#include <cstdint>

namespace imce::internal_profile_allocation_counter {

/// Whether this binary counts allocations: false under the standalone
/// LeakSanitizer and ThreadSanitizer, whose runtimes define the global
/// allocation functions, so that they are not replaced (and nothing is
/// counted).
[[nodiscard]] bool CountingAvailable() noexcept;

/// Starts counting the calling thread's allocations from zero.
void StartCounting() noexcept;

/// Stops counting.
/// @return The allocations of the calling thread since StartCounting().
[[nodiscard]] std::int64_t StopCounting() noexcept;

}  // namespace imce::internal_profile_allocation_counter

#endif  // IMCE_FOUNDATION_METERING_PROFILE_TESTS_SUPPORT_ALLOCATION_COUNTER_H_
