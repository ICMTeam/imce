// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The work of the error estimators of kernels.estimate, as raw
 *   counts.
 * Every cost counts (R10): an estimator adds to an EstimateWork the
 * observations it requested and compared and the assessments it returned,
 * with AddCount() of foundation.metering, so that a count never wraps. The
 * work of computing an observation (the solve behind it) is counted by the
 * code that computes it, not here.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_WORK_H_
#define IMCE_KERNELS_ESTIMATE_WORK_H_

#include <cstdint>

namespace imce {

/**
 * @brief Raw counts of the work of the error estimators.
 * @ingroup imce_kernels
 */
struct EstimateWork {
  /// Calls of the observation operator (one per resolution observed),
  /// whether or not the call succeeded.
  std::uint64_t observations = 0;
  /// Observation values compared: the length of the observation vector for
  /// each successful call.
  std::uint64_t observed_values = 0;
  /// Assessments returned with a number.
  std::uint64_t assessments = 0;
  /// Assessments returned as assessment_unavailable (no number).
  std::uint64_t unavailable = 0;
};

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_WORK_H_
