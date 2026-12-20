// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The deterministic work of kernels.space: raw counts of
 *   coefficient and source evaluations, assembled cells and linear solves,
 *   for the work model of docs/mathematics/error-and-cost.md section 5.
 *
 * Every function of kernels.space that does work adds it to the SpaceWork
 * it is given, also when it then fails: a failed solve costs what it did
 * (R10). A call refused by its checks before any work adds nothing. The
 * counts are raw; weights belong to the work model. They cover the three
 * costs benchmark B names: coefficient processing (coefficient
 * evaluations), assembly (assembled cells and source evaluations) and the
 * algebraic solution (linear solves and their unknowns).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_SPACE_WORK_H_
#define IMCE_KERNELS_SPACE_WORK_H_

#include <cstdint>

namespace imce {

/**
 * @brief Raw counts of the work of kernels.space; every count starts at
 *   zero and only grows.
 *
 * The counts are 64-bit and are not checked for overflow: a caller that
 * keeps one SpaceWork across more than @f$2^{63} - 1@f$ operations (or
 * unknowns, for linear_unknowns) must reset or replace it before then.
 * @note Not thread-safe: one SpaceWork is updated by one thread at a time.
 * @ingroup imce_kernels
 */
struct SpaceWork {
  /// Evaluations of the coefficient @f$a(x)@f$.
  std::int64_t coefficient_evaluations = 0;
  /// Evaluations of the source @f$f(x)@f$.
  std::int64_t source_evaluations = 0;
  /// Cell assemblies started (the conductance of the cell, then its share
  /// of the loads), whether or not they then succeeded.
  std::int64_t cells_assembled = 0;
  /// Tridiagonal linear solves started (one per SolveElliptic() call that
  /// assembled its system), successful or not.
  std::int64_t linear_solves = 0;
  /// Unknowns of all those linear solves, summed: @f$\sum (N - 1)@f$.
  std::int64_t linear_unknowns = 0;
  /// SolveElliptic() calls that passed their checks.
  std::int64_t elliptic_solves = 0;
  /// The elliptic solves among them that failed.
  std::int64_t failed_elliptic_solves = 0;
};

}  // namespace imce

#endif  // IMCE_KERNELS_SPACE_WORK_H_
