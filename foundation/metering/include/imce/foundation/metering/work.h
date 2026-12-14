// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Raw work counts: adding to a count with an overflow check.
 *
 * The deterministic work of docs/mathematics/error-and-cost.md section 5
 * is kept as raw counts (evaluations, solves, iterations, unknowns times
 * steps, bytes moved); the weights belong to the work model. Each kernel
 * holds its own counts and adds to them with AddCount(), so that a count
 * never wraps.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_WORK_H_
#define IMCE_FOUNDATION_METERING_WORK_H_

#include <cstdint>
#include <limits>

#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief Adds `amount` to `count`.
 * @param[in,out] count The count.
 * @param[in] amount What to add.
 * @return OK, or kOverflow when the sum would pass @f$2^{64} - 1@f$ (the
 *   count is then unchanged).
 * @note Not atomic: one count is updated by one thread at a time.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status AddCount(std::uint64_t& count,
                                     std::uint64_t amount) noexcept {
  if (amount > std::numeric_limits<std::uint64_t>::max() - count) {
    return Status(ErrorCode::kOverflow, "the work count would overflow");
  }
  count += amount;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_WORK_H_
