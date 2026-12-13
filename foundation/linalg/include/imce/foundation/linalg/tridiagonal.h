// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a tridiagonal system @f$A x = d@f$ by Gaussian
 *   elimination without pivoting (the Thomas algorithm), in any memory
 *   space.
 *
 * Written from the mathematics: for row @f$i@f$ of @f$A@f$ the entries
 * are @f$\ell_{i-1}@f$ (left of the diagonal, @f$i \ge 1@f$), @f$b_i@f$
 * and @f$u_i@f$ (right of the diagonal, @f$i \le n-2@f$). The forward
 * sweep forms the pivots @f$\beta_0 = b_0@f$,
 * @f$\beta_i = b_i - \ell_{i-1} w_{i-1}@f$ with @f$w_i = u_i / \beta_i@f$,
 * and @f$y_0 = d_0 / \beta_0@f$,
 * @f$y_i = (d_i - \ell_{i-1} y_{i-1}) / \beta_i@f$, or, when that
 * numerator is not finite (it overflowed), the same value as
 * @f$d_i / \beta_i - (\ell_{i-1} / \beta_i) y_{i-1}@f$, whose terms are
 * divided first; the back substitution gives @f$x_{n-1} = y_{n-1}@f$ and
 * @f$x_i = y_i - w_i x_{i+1}@f$. Without pivoting it is stable for
 * matrices that are, for example, diagonally dominant by rows or symmetric
 * positive definite; it stops at the first pivot that is zero or not
 * finite, and a solution with an element that is not finite (an overflow,
 * or a right-hand side that is not finite) is reported, not returned as a
 * success. No further scaling is done: where an intermediate value
 * underflows or overflows at the edges of the range of `double`, a finite
 * solution may lose accuracy.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_TRIDIAGONAL_H_
#define IMCE_FOUNDATION_LINALG_TRIDIAGONAL_H_

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {
namespace internal_linalg {

/**
 * @brief Whether two vectors share any memory, also when they are exactly
 *   the same elements; judged on their spans.
 * @param[in] a A vector.
 * @param[in] b A vector.
 * @return `true` when `a` and `b` reach a common address range.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool SharesMemory(const VectorView& a,
                                       const VectorView& b) noexcept {
  return OverlapOtherwise(a, b) ||
         (a.size() != 0 && b.size() != 0 && a.data() == b.data());
}

}  // namespace internal_linalg

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

/**
 * @brief Solves @f$A x = d@f$ for the tridiagonal @f$A@f$ of `lower`,
 *   `diagonal` and `upper`, overwriting `rhs` (@f$d@f$) with @f$x@f$, in
 *   the space of the vectors, by one sequential pass (one work item).
 *
 * Completes before it returns. With @f$n@f$ = `diagonal.size()`, `lower`
 * and `upper` hold @f$\max(n-1, 0)@f$ elements, `rhs` @f$n@f$ and
 * `workspace` at least @f$\max(n-1, 0)@f$; the first @f$n-1@f$ elements of
 * `workspace` receive @f$w@f$. `rhs` and `workspace` must share no memory
 * with each other or with the coefficients; the coefficients may share
 * memory among themselves. On ErrorCode::kNumerical the contents of `rhs`
 * and `workspace` are unspecified; on the checks before it, they are
 * unchanged.
 * @param[in] lower @f$\ell@f$, the entries below the diagonal (read only).
 * @param[in] diagonal @f$b@f$, the diagonal (read only).
 * @param[in] upper @f$u@f$, the entries above the diagonal (read only).
 * @param[in,out] rhs @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] workspace At least @f$\max(n-1, 0)@f$ elements.
 * @return Status::Ok(); ErrorCode::kShape when a size is not as above;
 *   ErrorCode::kInvalidArgument when `rhs` or `workspace` shares memory
 *   with another argument; ErrorCode::kMemoryAccess when the vectors are
 *   not all in the space of `diagonal`; ErrorCode::kNumerical when a pivot
 *   @f$\beta_i@f$ is zero or not finite or an element of the computed
 *   solution is not finite; otherwise the failures of
 *   ParallelReduce (ErrorCode::kUnavailable for device vectors without
 *   the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SolveTridiagonal(
    const VectorView& lower, const VectorView& diagonal,
    const VectorView& upper, const VectorView& rhs,
    const VectorView& workspace) noexcept {
  const extent_t n = diagonal.size();
  const extent_t off = n == 0 ? 0 : n - 1;
  if (lower.size() != off || upper.size() != off || rhs.size() != n ||
      workspace.size() < off) {
    return Status(ErrorCode::kShape,
                  "a tridiagonal system of n rows needs n - 1 entries "
                  "below and above the diagonal, a right-hand side of n "
                  "and a workspace of at least n - 1");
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
  // The term returns 0 on success, i + 1 for a failing pivot of row i and
  // -1 for a solution with an element that is not finite.
  Result<double> failed = ParallelReduce(
      b.space(), n == 0 ? 0 : 1,
      {l.elements(), b.elements(), u.elements(), x.elements(), w.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        double beta = b.AtLinear(0);
        if (beta == 0.0 || !internal_linalg::IsFinite(beta)) {
          return 1.0;
        }
        x.AtLinear(0) = x.AtLinear(0) / beta;
        for (index_t i = 1; i < n; ++i) {
          w.AtLinear(i - 1) = u.AtLinear(i - 1) / beta;
          beta = b.AtLinear(i) - (l.AtLinear(i - 1) * w.AtLinear(i - 1));
          if (beta == 0.0 || !internal_linalg::IsFinite(beta)) {
            return static_cast<double>(i + 1);
          }
          const double numerator =
              x.AtLinear(i) - (l.AtLinear(i - 1) * x.AtLinear(i - 1));
          x.AtLinear(i) =
              internal_linalg::IsFinite(numerator)
                  ? numerator / beta
                  : (x.AtLinear(i) / beta) -
                        ((l.AtLinear(i - 1) / beta) * x.AtLinear(i - 1));
        }
        bool finite = internal_linalg::IsFinite(x.AtLinear(n - 1));
        for (index_t i = n - 2; i >= 0; --i) {
          x.AtLinear(i) -= w.AtLinear(i) * x.AtLinear(i + 1);
          finite = finite && internal_linalg::IsFinite(x.AtLinear(i));
        }
        return finite ? 0.0 : -1.0;
      });
  if (!failed.ok()) {
    return failed.status();
  }
  if (*failed < 0.0) {
    return Status(ErrorCode::kNumerical,
                  "the computed solution has an element that is not finite");
  }
  if (*failed != 0.0) {
    return Status(ErrorCode::kNumerical,
                  "the elimination met a pivot that is zero or not "
                  "finite");
  }
  return Status::Ok();
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_TRIDIAGONAL_H_
