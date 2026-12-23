// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a cyclic (periodic) tridiagonal system
 *   @f$A x = d@f$ by elimination of the last unknown (a bordered
 *   tridiagonal solve), in any memory space.
 *
 * Written from the mathematics. Row @f$i@f$ of @f$A@f$, @f$0 \le i < n@f$,
 * reads @f$\ell_i x_{i-1} + b_i x_i + u_i x_{i+1} = d_i@f$ with the indices
 * taken modulo @f$n@f$: @f$\ell_0@f$ couples row 0 to @f$x_{n-1}@f$ and
 * @f$u_{n-1}@f$ couples row @f$n-1@f$ to @f$x_0@f$. Coefficients that meet
 * the same unknown add, and are added before the elimination (for
 * @f$n = 2@f$, @f$a_{01} = \ell_0 + u_0@f$ and @f$a_{10} = \ell_1 + u_1@f$,
 * each rounded once; for @f$n = 1@f$, @f$a_{00} = \ell_0 + b_0 + u_0@f$ by
 * compensated summation, so that coefficients that cancel exactly leave
 * the remaining one exactly). For @f$n \ge 2@f$, with @f$k = n-1@f$
 * and @f$T@f$ the tridiagonal leading block of rows and columns 0 to
 * @f$k-1@f$, the first @f$k@f$ rows read
 * @f$T x' = d' - x_{n-1} v@f$ with
 * @f$v = \ell_0 e_0 + u_{k-1} e_{k-1}@f$. Gaussian elimination without
 * pivoting (one factorisation of @f$T@f$, as in tridiagonal.h) gives
 * @f$y = T^{-1} d'@f$ and @f$z = T^{-1} v@f$, so
 * @f$x' = y - x_{n-1} z@f$; the last row then gives
 * @f$x_{n-1} = (d_{n-1} - u_{n-1} y_0 - \ell_{n-1} y_{k-1}) /
 * (b_{n-1} - u_{n-1} z_0 - \ell_{n-1} z_{k-1})@f$. The method is stable for
 * matrices that are, for example, diagonally dominant by rows; it stops at
 * the first pivot of @f$T@f$, or a final denominator, that is zero or not
 * finite (even when @f$A@f$ is regular), and reports a solution with an
 * element that is not finite. No scaling is done: an intermediate value
 * that underflows or overflows at the edges of the range of `double` may
 * cost accuracy.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_CYCLIC_TRIDIAGONAL_H_
#define IMCE_FOUNDATION_LINALG_CYCLIC_TRIDIAGONAL_H_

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
 * @brief The cyclic elimination as one sequential work item.
 * @param[in] l @f$\ell@f$ (read only).
 * @param[in] b @f$b@f$ (read only).
 * @param[in] u @f$u@f$ (read only).
 * @param[in,out] x @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] w At least @f$2n - 3@f$ elements: the multipliers of @f$T@f$
 *   (@f$n - 2@f$), then @f$z@f$ (@f$n - 1@f$).
 * @param[in] n The number of rows, at least 1.
 * @return kSolved, kBadPivot or kNotFinite.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double EliminateCyclic(
    const VectorView& l, const VectorView& b, const VectorView& u,
    const VectorView& x, const VectorView& w, index_t n) noexcept {
  if (n == 1) {
    const double a = internal_linalg::SumOfThree(l.AtLinear(0), b.AtLinear(0),
                                                 u.AtLinear(0));
    if (!IsUsablePivot(a)) {
      return kBadPivot;
    }
    x.AtLinear(0) = x.AtLinear(0) / a;
    return IsFinite(x.AtLinear(0)) ? kSolved : kNotFinite;
  }
  const index_t k = n - 1;
  const index_t z = k - 1;  // the offset of z in w
  // v_i: l_0 in row 0 and u_{k-1} in row k - 1 (their sum when k = 1).
  const auto v = [&](index_t i) {
    return (i == 0 ? l.AtLinear(0) : 0.0) +
           (i == k - 1 ? u.AtLinear(k - 1) : 0.0);
  };
  double beta = b.AtLinear(0);
  if (!IsUsablePivot(beta)) {
    return kBadPivot;
  }
  x.AtLinear(0) = x.AtLinear(0) / beta;
  w.AtLinear(z) = v(0) / beta;
  for (index_t i = 1; i < k; ++i) {
    w.AtLinear(i - 1) = u.AtLinear(i - 1) / beta;
    beta = b.AtLinear(i) - (l.AtLinear(i) * w.AtLinear(i - 1));
    if (!IsUsablePivot(beta)) {
      return kBadPivot;
    }
    x.AtLinear(i) =
        (x.AtLinear(i) - (l.AtLinear(i) * x.AtLinear(i - 1))) / beta;
    w.AtLinear(z + i) = (v(i) - (l.AtLinear(i) * w.AtLinear(z + i - 1))) / beta;
  }
  for (index_t i = k - 2; i >= 0; --i) {
    x.AtLinear(i) -= w.AtLinear(i) * x.AtLinear(i + 1);
    w.AtLinear(z + i) -= w.AtLinear(i) * w.AtLinear(z + i + 1);
  }
  // The last row's coefficients of x_0 and x_{k-1}: one coefficient,
  // their sum, when k = 1.
  const double first = k == 1 ? u.AtLinear(k) + l.AtLinear(k) : u.AtLinear(k);
  const double before = k == 1 ? 0.0 : l.AtLinear(k);
  const double denominator = b.AtLinear(k) - (first * w.AtLinear(z)) -
                             (before * w.AtLinear(z + k - 1));
  if (!IsUsablePivot(denominator)) {
    return kBadPivot;
  }
  const double last =
      (x.AtLinear(k) - (first * x.AtLinear(0)) - (before * x.AtLinear(k - 1))) /
      denominator;
  x.AtLinear(k) = last;
  bool finite = IsFinite(last);
  for (index_t i = 0; i < k; ++i) {
    x.AtLinear(i) -= last * w.AtLinear(z + i);
    finite = finite && IsFinite(x.AtLinear(i));
  }
  return finite ? kSolved : kNotFinite;
}

}  // namespace internal_structured

/**
 * @brief Solves @f$A x = d@f$ for the cyclic tridiagonal @f$A@f$ of
 *   `lower`, `diagonal` and `upper`, overwriting `rhs` (@f$d@f$) with
 *   @f$x@f$, in the space of the vectors, by one sequential pass (one work
 *   item).
 *
 * Completes before it returns. With @f$n@f$ = `diagonal.size()`, `lower`,
 * `upper` and `rhs` hold @f$n@f$ elements (`lower[0]` and `upper[n-1]` the
 * corner coefficients of the file description) and `workspace` at least
 * @f$\max(2n-3, 0)@f$. `rhs` and `workspace` must share no memory with
 * each other or with the coefficients; the coefficients may share memory
 * among themselves. On ErrorCode::kNumerical the contents of `rhs` and
 * `workspace` are unspecified; on the checks before it, they are
 * unchanged.
 * @param[in] lower @f$\ell@f$, the coefficients of @f$x_{i-1}@f$ (read
 *   only).
 * @param[in] diagonal @f$b@f$, the diagonal (read only).
 * @param[in] upper @f$u@f$, the coefficients of @f$x_{i+1}@f$ (read only).
 * @param[in,out] rhs @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] workspace At least @f$\max(2n-3, 0)@f$ elements.
 * @return Status::Ok(); ErrorCode::kOverflow when @f$2n - 3@f$ does not
 *   fit `extent_t`; ErrorCode::kShape when a size is not as above;
 *   ErrorCode::kInvalidArgument when `rhs` or `workspace` shares memory
 *   with another argument; ErrorCode::kMemoryAccess when the vectors are
 *   not all in the space of `diagonal`; ErrorCode::kNumerical when a pivot
 *   of @f$T@f$ or the final denominator is zero or not finite or an
 *   element of the computed solution is not finite; otherwise the failures
 *   of ParallelReduce (ErrorCode::kUnavailable for device vectors without
 *   the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SolveCyclicTridiagonal(
    const VectorView& lower, const VectorView& diagonal,
    const VectorView& upper, const VectorView& rhs,
    const VectorView& workspace) noexcept {
  const extent_t n = diagonal.size();
  extent_t needed = 0;  // max(2n - 3, 0)
  if (n >= 2 && !internal_linalg::AddExtents(n - 2, n - 1, needed)) {
    return Status(ErrorCode::kOverflow,
                  "the workspace of the system does not fit extent_t");
  }
  if (lower.size() != n || upper.size() != n || rhs.size() != n ||
      workspace.size() < needed) {
    return Status(ErrorCode::kShape,
                  "a cyclic tridiagonal system of n rows needs n entries "
                  "below, on and above the diagonal, a right-hand side of n "
                  "and a workspace of at least 2n - 3");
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
  Result<double> outcome = ParallelReduce(
      b.space(), n == 0 ? 0 : 1,
      {l.elements(), b.elements(), u.elements(), x.elements(), w.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        return internal_structured::EliminateCyclic(l, b, u, x, w, n);
      });
  if (!outcome.ok()) {
    return outcome.status();
  }
  return internal_linalg::OutcomeStatus(*outcome);
}

#ifdef __CUDACC__
}  // namespace imce::inline device_compiled
#else
}  // namespace imce::inline host_compiled
#endif

#endif  // IMCE_FOUNDATION_LINALG_CYCLIC_TRIDIAGONAL_H_
