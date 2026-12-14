// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.metering.no_exceptions:
// the public headers of foundation.metering, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8).
#include <cstdint>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  ManualClock clock;
  if (!clock.Advance(Nanoseconds(1)).ok()) {
    return Status(ErrorCode::kInternal, "clock");
  }
  const Result<TimeBudget> budget = MakeTimeBudget(clock, Nanoseconds(5));
  if (!budget.ok() || !budget->Elapsed().ok() || !budget->Remaining().ok() ||
      budget->Exhausted()) {
    return Status(ErrorCode::kInternal, "budget");
  }
  Timer timer(SteadyClock());
  if (!timer.Start().ok() || !timer.Stop().ok() || !timer.Elapsed().ok() ||
      !timer.Last().ok() || !timer.Average().ok()) {
    return Status(ErrorCode::kInternal, "timer");
  }
  timer.Reset();
  std::uint64_t count = 0;
  if (!AddCount(count, 1).ok()) {
    return Status(ErrorCode::kInternal, "count");
  }
  if (!AddBytes(ByteAmount::Measured(1), ByteAmount::Estimated(1)).ok() ||
      !SubtractBytes(ByteAmount::Measured(1), ByteAmount::Measured(1)).ok() ||
      !PeakHostMemory().ok() || !CurrentHostMemory().ok() ||
      !MeasureDeviceMemory().ok()) {
    return Status(ErrorCode::kInternal, "resources");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
