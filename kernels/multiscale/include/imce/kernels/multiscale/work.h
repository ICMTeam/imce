// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The deterministic work of kernels.multiscale: raw counts of
 *   coefficient evaluations and effective-coefficient computations, for the
 *   work model of docs/mathematics/error-and-cost.md section 5.
 *
 * Every function of kernels.multiscale that does work adds it to the
 * MultiscaleWork it is given, also when it then fails: a failed computation
 * costs what it did (R10). A call refused by its checks before any work
 * adds nothing. The counts are raw; weights belong to the work model. They
 * are the cost of coefficient processing that benchmark B names for the
 * coarse effective model (docs/mathematics/benchmarks.md, section B).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MULTISCALE_WORK_H_
#define IMCE_KERNELS_MULTISCALE_WORK_H_

#include <cstdint>

namespace imce {

/**
 * @brief Raw counts of the work of kernels.multiscale; every count starts
 *   at zero and only grows.
 *
 * The counts are 64-bit and are not checked for overflow: a caller that
 * keeps one MultiscaleWork across more than @f$2^{63} - 1@f$ operations
 * must reset or replace it before then.
 * @note Not thread-safe: one MultiscaleWork is updated by one thread at a
 *   time.
 * @ingroup imce_kernels
 */
struct MultiscaleWork {
  /// Evaluations of the fine-scale coefficient @f$a(y)@f$, including one
  /// whose value is then rejected.
  std::int64_t coefficient_evaluations = 0;
  /// EffectiveCoefficient() calls that passed their checks.
  std::int64_t effective_coefficients = 0;
  /// The effective-coefficient computations among them that failed.
  std::int64_t failed_effective_coefficients = 0;
};

}  // namespace imce

#endif  // IMCE_KERNELS_MULTISCALE_WORK_H_
