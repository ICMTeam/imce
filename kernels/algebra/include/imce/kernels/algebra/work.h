// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The deterministic work of kernels.algebra: raw counts of
 *   residual and Jacobian evaluations, linear solves, Newton iterations
 *   and nonlinear solves, for the work model of
 *   docs/mathematics/error-and-cost.md section 5.
 *
 * Every function of kernels.algebra that does work adds it to the
 * AlgebraWork it is given, also when it then fails: a failed solve costs
 * what it did (R10). A call refused by its checks before any work adds
 * nothing. The counts are raw; weights belong to the work model.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_WORK_H_
#define IMCE_KERNELS_ALGEBRA_WORK_H_

#include <cstdint>

namespace imce {

/**
 * @brief Raw counts of the work of kernels.algebra; every count starts at
 *   zero and only grows.
 *
 * The counts are 64-bit and are not checked for overflow: a caller that
 * keeps one AlgebraWork across more than @f$2^{63} - 1@f$ operations (or
 * unknowns, for linear_unknowns) must reset or replace it before then.
 * @note Not thread-safe: one AlgebraWork is updated by one thread at a
 *   time.
 * @ingroup imce_kernels
 */
struct AlgebraWork {
  /// Evaluations of a residual @f$F(x)@f$.
  std::int64_t residual_evaluations = 0;
  /// Evaluations of a Jacobian @f$J(x) = F'(x)@f$.
  std::int64_t jacobian_evaluations = 0;
  /// Dense linear solves (each an LU factorisation with partial pivoting
  /// and the two triangular solves), successful or not.
  std::int64_t linear_solves = 0;
  /// Unknowns of all those linear solves, summed: @f$\sum n@f$.
  std::int64_t linear_unknowns = 0;
  /// Newton iterations: each one solves for a step and takes it.
  std::int64_t newton_iterations = 0;
  /// Nonlinear solves started (SolveNewton calls that passed their
  /// checks), successful or not.
  std::int64_t nonlinear_solves = 0;
  /// The nonlinear solves among them that failed.
  std::int64_t failed_nonlinear_solves = 0;
};

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_WORK_H_
