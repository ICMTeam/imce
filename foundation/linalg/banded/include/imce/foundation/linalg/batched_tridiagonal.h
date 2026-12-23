// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a batch of independent tridiagonal systems of one
 *   size, one work item per system, in any memory space: on the device the
 *   systems are solved concurrently.
 *
 * Written from the mathematics. System @f$s@f$ of @f$S@f$ has @f$n@f$ rows;
 * its entries are stored one system after the other: for row @f$i@f$ of
 * system @f$s@f$, @f$\ell_{i-1}@f$ is element @f$s (n-1) + i - 1@f$ of
 * `lower`, @f$b_i@f$ element @f$s n + i@f$ of `diagonal`, @f$u_i@f$ element
 * @f$s (n-1) + i@f$ of `upper` and @f$d_i@f$ element @f$s n + i@f$ of
 * `rhs`. Each system is solved by Gaussian elimination without pivoting
 * (the Thomas algorithm) as in tridiagonal.h: the pivots
 * @f$\beta_0 = b_0@f$, @f$\beta_i = b_i - \ell_{i-1} w_{i-1}@f$ with
 * @f$w_i = u_i / \beta_i@f$, @f$y_0 = d_0 / \beta_0@f$,
 * @f$y_i = (d_i - \ell_{i-1} y_{i-1}) / \beta_i@f$, or, when that
 * numerator is not finite, @f$d_i / \beta_i - (\ell_{i-1} / \beta_i)
 * y_{i-1}@f$, and @f$x_{n-1} = y_{n-1}@f$, @f$x_i = y_i - w_i x_{i+1}@f$.
 * It is stable for matrices that are, for example, diagonally dominant by
 * rows or symmetric positive definite; a system stops at its first pivot
 * that is zero or not finite, and a solution with an element that is not
 * finite is reported. No further scaling is done.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BATCHED_TRIDIAGONAL_H_
#define IMCE_FOUNDATION_LINALG_BATCHED_TRIDIAGONAL_H_

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/linalg/structured_internal.h"
#include "imce/foundation/linalg/tridiagonal.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/parallel.h"

#ifdef __CUDACC__
namespace imce::inline device_compiled {
#else
namespace imce::inline host_compiled {
#endif

namespace internal_structured {

using internal_linalg::IsFinite;
using internal_linalg::IsUsablePivot;
using internal_linalg::kBadPivot;
using internal_linalg::kNotFinite;
using internal_linalg::kSolved;

/**
 * @brief The Thomas elimination of system `s` of a batch, one work item.
 * @param[in] l @f$\ell@f$ of every system (read only).
 * @param[in] b @f$b@f$ of every system (read only).
 * @param[in] u @f$u@f$ of every system (read only).
 * @param[in,out] x @f$d@f$ of every system on entry; @f$x@f$ of system
 *   `s` on success.
 * @param[out] w The multipliers, @f$n - 1@f$ per system.
 * @param[in] n The rows of a system, at least 1.
 * @param[in] s The system.
 * @return kSolved, kBadPivot or kNotFinite.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double EliminateBatchedSystem(
    const VectorView& l, const VectorView& b, const VectorView& u,
    const VectorView& x, const VectorView& w, index_t n, index_t s) noexcept {
  const index_t off = s * (n - 1);  // first entry of l, u and w
  const index_t row = s * n;        // first entry of b and x
  double beta = b.AtLinear(row);
  if (!IsUsablePivot(beta)) {
    return kBadPivot;
  }
  x.AtLinear(row) = x.AtLinear(row) / beta;
  for (index_t i = 1; i < n; ++i) {
    w.AtLinear(off + i - 1) = u.AtLinear(off + i - 1) / beta;
    const double ell = l.AtLinear(off + i - 1);
    beta = b.AtLinear(row + i) - (ell * w.AtLinear(off + i - 1));
    if (!IsUsablePivot(beta)) {
      return kBadPivot;
    }
    const double numerator =
        x.AtLinear(row + i) - (ell * x.AtLinear(row + i - 1));
    x.AtLinear(row + i) = IsFinite(numerator)
                              ? numerator / beta
                              : (x.AtLinear(row + i) / beta) -
                                    ((ell / beta) * x.AtLinear(row + i - 1));
  }
  bool finite = IsFinite(x.AtLinear(row + n - 1));
  for (index_t i = n - 2; i >= 0; --i) {
    x.AtLinear(row + i) -= w.AtLinear(off + i) * x.AtLinear(row + i + 1);
    finite = finite && IsFinite(x.AtLinear(row + i));
  }
  return finite ? kSolved : kNotFinite;
}

}  // namespace internal_structured

/**
 * @brief Solves the `systems` independent tridiagonal systems
 *   @f$A_s x_s = d_s@f$ of `lower`, `diagonal` and `upper`, overwriting
 *   `rhs` with the solutions, in the space of the vectors, one work item
 *   per system (concurrently on the device).
 *
 * Completes before it returns. With @f$S@f$ = `systems` and @f$n@f$ =
 * `diagonal.size()` / @f$S@f$ rows per system (`diagonal.size()` a
 * multiple of @f$S@f$; every size 0 when @f$S = 0@f$), `lower` and `upper`
 * hold @f$S \max(n-1, 0)@f$ elements, `rhs` @f$S n@f$ and `workspace` at
 * least @f$S \max(n-1, 0)@f$, stored as in the file description. `rhs` and
 * `workspace` must share no memory with each other or with the
 * coefficients; the coefficients may share memory among themselves. On
 * ErrorCode::kNumerical the systems that failed leave their part of `rhs`
 * and `workspace` unspecified, and the others hold their solutions; which
 * systems failed is not reported. On the checks before it, `rhs` and
 * `workspace` are unchanged.
 * @param[in] systems @f$S \ge 0@f$, the number of systems.
 * @param[in] lower @f$\ell@f$ of every system (read only).
 * @param[in] diagonal @f$b@f$ of every system (read only).
 * @param[in] upper @f$u@f$ of every system (read only).
 * @param[in,out] rhs @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] workspace At least @f$S \max(n-1, 0)@f$ elements.
 * @return Status::Ok(); ErrorCode::kInvalidArgument when `systems` is
 *   negative, or when `rhs` or `workspace` shares memory with another
 *   argument; ErrorCode::kShape when a size is not as above;
 *   ErrorCode::kMemoryAccess when the vectors are not all in the space of
 *   `diagonal`; ErrorCode::kNumerical when a system meets a pivot that is
 *   zero or not finite or its computed solution has an element that is
 *   not finite; otherwise the failures of ParallelReduce
 *   (ErrorCode::kUnavailable for device vectors without the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SolveTridiagonalBatched(
    extent_t systems, const VectorView& lower, const VectorView& diagonal,
    const VectorView& upper, const VectorView& rhs,
    const VectorView& workspace) noexcept {
  if (systems < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the number of systems must not be negative");
  }
  const extent_t total = diagonal.size();
  const extent_t n = systems == 0 ? 0 : total / systems;
  // S (n - 1) = total - S cannot overflow.
  const extent_t off = n == 0 ? 0 : total - systems;
  if ((systems == 0 ? total != 0 : total % systems != 0) ||
      lower.size() != off || upper.size() != off || rhs.size() != total ||
      workspace.size() < off) {
    return Status(ErrorCode::kShape,
                  "a batch of S tridiagonal systems of n rows needs S n "
                  "diagonal entries, S (n - 1) entries below and above, a "
                  "right-hand side of S n and a workspace of at least "
                  "S (n - 1)");
  }
  using internal_linalg::SharesMemory;
  if (SharesMemory(rhs, lower) || SharesMemory(rhs, diagonal) ||
      SharesMemory(rhs, upper) || SharesMemory(workspace, lower) ||
      SharesMemory(workspace, diagonal) || SharesMemory(workspace, upper) ||
      SharesMemory(workspace, rhs)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the right-hand side and the workspace must share no "
                  "memory with each other or with the coefficients");
  }
  const VectorView l = lower;
  const VectorView b = diagonal;
  const VectorView u = upper;
  const VectorView x = rhs;
  const VectorView w = workspace;
  Result<double> failed = ParallelReduce(
      b.space(), n == 0 ? 0 : systems,
      {l.elements(), b.elements(), u.elements(), x.elements(), w.elements()},
      [=] IMCE_HOST_DEVICE(index_t s) {
        // Counts the failed systems: a sum of ones is exact in any order.
        return internal_structured::EliminateBatchedSystem(
                   l, b, u, x, w, n, s) == internal_linalg::kSolved
                   ? 0.0
                   : 1.0;
      });
  if (!failed.ok()) {
    return failed.status();
  }
  if (*failed != 0.0) {
    return Status(ErrorCode::kNumerical,
                  "a system met a pivot that is zero or not finite, or its "
                  "computed solution has an element that is not finite");
  }
  return Status::Ok();
}

#ifdef __CUDACC__
}  // namespace imce::inline device_compiled
#else
}  // namespace imce::inline host_compiled
#endif

#endif  // IMCE_FOUNDATION_LINALG_BATCHED_TRIDIAGONAL_H_
