// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The work of the spatial, algebraic and model-error estimators of
 *   kernels.estimate, as raw counts.
 * Every cost counts (R10): each estimator adds its work to a
 * SpatialEstimateWork with AddCount() of foundation.metering, so that a
 * count never wraps. The work of computing an observation (the solve
 * behind it) is counted by the code that computes it, not here.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_SPATIAL_WORK_H_
#define IMCE_KERNELS_ESTIMATE_SPATIAL_WORK_H_

#include <cstdint>

namespace imce {

/**
 * @brief Raw counts of the work of the spatial, algebraic and model-error
 *   estimators; every count starts at zero and only grows.
 * @note Not thread-safe: one SpatialEstimateWork is updated by one thread
 *   at a time.
 * @ingroup imce_kernels
 */
struct SpatialEstimateWork {
  /// Calls of the mesh observation operator (one per mesh observed),
  /// whether or not the call succeeded.
  std::uint64_t observations = 0;
  /// Observation values received: the length of the observation vector
  /// for each successful call.
  std::uint64_t observed_values = 0;
  /// Mesh-doubling assessments returned with a number.
  std::uint64_t assessments = 0;
  /// Mesh-doubling assessments returned as assessment_unavailable.
  std::uint64_t unavailable = 0;
  /// Residual entries computed by the algebraic bound (one per interior
  /// node).
  std::uint64_t residuals = 0;
  /// Algebraic error bounds returned.
  std::uint64_t algebraic_bounds = 0;
  /// Model-error bounds returned.
  std::uint64_t model_error_bounds = 0;
};

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_SPATIAL_WORK_H_
