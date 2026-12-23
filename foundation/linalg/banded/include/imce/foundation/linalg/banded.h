// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a banded system @f$A x = d@f$ by LU factorisation
 *   with partial (row) pivoting, in any memory space.
 *
 * Written from the mathematics. @f$A@f$ has @f$n@f$ rows, @f$k_l@f$
 * diagonals below the main diagonal and @f$k_u@f$ above it:
 * @f$a_{ij} = 0@f$ unless @f$-k_u \le i - j \le k_l@f$. It is given in band
 * storage, column by column: @f$a_{ij}@f$ is element
 * @f$(k_u + i - j) + j (k_l + k_u + 1)@f$ of `band` (the layout of LAPACK's
 * band storage); the elements of `band` that stand for positions outside
 * the matrix (@f$i < 0@f$ or @f$i \ge n@f$) are not read. The elimination
 * copies @f$A@f$ into a workspace of @f$2 k_l + k_u + 1@f$ rows per column,
 * the extra @f$k_l@f$ rows taking the fill-in of the row interchanges, so
 * that @f$U@f$ has @f$k_l + k_u@f$ diagonals above its main diagonal. For
 * column @f$j@f$ it takes as pivot the first element of largest magnitude
 * among rows @f$j@f$ to @f$\min(n-1, j+k_l)@f$, interchanges that row with
 * row @f$j@f$ in the matrix and in @f$d@f$, and subtracts multiples of row
 * @f$j@f$ from the rows below; back substitution with @f$U@f$ then gives
 * @f$x@f$. With partial pivoting the growth of the entries is bounded by
 * @f$2^{n-1}@f$ in theory and small in practice; the method stops at the
 * first pivot that is zero or not finite (a singular matrix, or entries
 * that are not finite) and reports a solution with an element that is not
 * finite. No scaling is done: an intermediate value that underflows or
 * overflows at the edges of the range of `double` may cost accuracy.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BANDED_H_
#define IMCE_FOUNDATION_LINALG_BANDED_H_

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
using internal_linalg::Magnitude;

/**
 * @brief The banded factorisation and solve as one sequential work item.
 * @param[in] band The band storage of @f$A@f$ (read only).
 * @param[in,out] x @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] w At least @f$(2 k_l + k_u + 1) n@f$ elements.
 * @param[in] n The number of rows.
 * @param[in] kl @f$k_l@f$.
 * @param[in] ku @f$k_u@f$.
 * @return kSolved, kBadPivot or kNotFinite.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double EliminateBanded(const VectorView& band,
                                               const VectorView& x,
                                               const VectorView& w, index_t n,
                                               index_t kl,
                                               index_t ku) noexcept {
  const index_t kv = kl + ku;
  const index_t lda = kv + 1;
  const index_t ldw = kv + kl + 1;
  // a_ij of the workspace, for j - kv <= i <= j + kl.
  const auto at = [&](index_t i, index_t j) -> double& {
    return w.AtLinear(kv + i - j + (j * ldw));
  };
  for (index_t j = 0; j < n; ++j) {
    for (index_t r = 0; r < ldw; ++r) {
      const index_t i = r - kv + j;
      w.AtLinear(r + (j * ldw)) =
          r >= kl && i >= 0 && i < n ? band.AtLinear(r - kl + (j * lda)) : 0.0;
    }
  }
  for (index_t j = 0; j < n; ++j) {
    const index_t last = j + kl < n ? j + kl : n - 1;
    const index_t end = j + kv < n ? j + kv : n - 1;
    index_t p = j;
    double largest = Magnitude(at(j, j));
    for (index_t i = j + 1; i <= last; ++i) {
      if (Magnitude(at(i, j)) > largest) {
        largest = Magnitude(at(i, j));
        p = i;
      }
    }
    if (!IsUsablePivot(at(p, j))) {
      return kBadPivot;
    }
    if (p != j) {
      for (index_t k = j; k <= end; ++k) {
        const double swapped = at(j, k);
        at(j, k) = at(p, k);
        at(p, k) = swapped;
      }
      const double swapped = x.AtLinear(j);
      x.AtLinear(j) = x.AtLinear(p);
      x.AtLinear(p) = swapped;
    }
    for (index_t i = j + 1; i <= last; ++i) {
      const double multiplier = at(i, j) / at(j, j);
      for (index_t k = j + 1; k <= end; ++k) {
        at(i, k) -= multiplier * at(j, k);
      }
      x.AtLinear(i) -= multiplier * x.AtLinear(j);
    }
  }
  bool finite = true;
  for (index_t i = n - 1; i >= 0; --i) {
    const index_t end = i + kv < n ? i + kv : n - 1;
    double sum = x.AtLinear(i);
    for (index_t k = i + 1; k <= end; ++k) {
      sum -= at(i, k) * x.AtLinear(k);
    }
    x.AtLinear(i) = sum / at(i, i);
    finite = finite && IsFinite(x.AtLinear(i));
  }
  return finite ? kSolved : kNotFinite;
}

}  // namespace internal_structured

/**
 * @brief Solves @f$A x = d@f$ for the banded @f$A@f$ of `band`, with
 *   @f$k_l@f$ = `lower_bandwidth` and @f$k_u@f$ = `upper_bandwidth`,
 *   overwriting `rhs` (@f$d@f$) with @f$x@f$, in the space of the vectors,
 *   by one sequential pass (one work item).
 *
 * Completes before it returns. With @f$n@f$ = `rhs.size()`, @f$k_l@f$ and
 * @f$k_u@f$ are at most @f$\max(n-1, 0)@f$, `band` holds
 * @f$(k_l + k_u + 1) n@f$ elements in the band storage of the file
 * description and `workspace` at least @f$(2 k_l + k_u + 1) n@f$; the
 * first @f$(2 k_l + k_u + 1) n@f$ elements of `workspace` receive the
 * factor @f$U@f$ and the multipliers. `rhs` and `workspace` must share no
 * memory with each other or with `band`. On ErrorCode::kNumerical the
 * contents of `rhs` and `workspace` are unspecified; on the checks before
 * it, they are unchanged. `band` is never written.
 * @param[in] lower_bandwidth @f$k_l@f$, the diagonals below the main one.
 * @param[in] upper_bandwidth @f$k_u@f$, the diagonals above the main one.
 * @param[in] band @f$A@f$ in band storage (read only).
 * @param[in,out] rhs @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] workspace At least @f$(2 k_l + k_u + 1) n@f$ elements.
 * @return Status::Ok(); ErrorCode::kInvalidArgument when a bandwidth is
 *   negative, or when `rhs` or `workspace` shares memory with another
 *   argument; ErrorCode::kShape when a bandwidth exceeds
 *   @f$\max(n-1, 0)@f$ or a size is not as above; ErrorCode::kOverflow
 *   when @f$(2 k_l + k_u + 1) n@f$ does not fit `extent_t`;
 *   ErrorCode::kMemoryAccess when the vectors are not all in the space of
 *   `rhs`; ErrorCode::kNumerical when a pivot is zero or not finite or an
 *   element of the computed solution is not finite; otherwise the failures
 *   of ParallelReduce (ErrorCode::kUnavailable for device vectors without
 *   the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SolveBanded(extent_t lower_bandwidth,
                                        extent_t upper_bandwidth,
                                        const VectorView& band,
                                        const VectorView& rhs,
                                        const VectorView& workspace) noexcept {
  if (lower_bandwidth < 0 || upper_bandwidth < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a bandwidth must not be negative");
  }
  const extent_t n = rhs.size();
  const extent_t largest = n == 0 ? 0 : n - 1;
  if (lower_bandwidth > largest || upper_bandwidth > largest) {
    return Status(ErrorCode::kShape,
                  "a bandwidth of a system of n rows is at most n - 1");
  }
  // kl + ku + 1 and 2 kl + ku + 1, then times n.
  using internal_linalg::AddExtents;
  using internal_linalg::MultiplyExtents;
  extent_t rows = 0;
  extent_t workspace_rows = 0;
  extent_t stored = 0;
  extent_t needed = 0;
  if (!AddExtents(lower_bandwidth, upper_bandwidth, rows) ||
      !AddExtents(rows, 1, rows) ||
      !AddExtents(rows, lower_bandwidth, workspace_rows) ||
      !MultiplyExtents(rows, n, stored) ||
      !MultiplyExtents(workspace_rows, n, needed)) {
    return Status(ErrorCode::kOverflow,
                  "the band storage or the workspace of the system does not "
                  "fit extent_t");
  }
  if (band.size() != stored || workspace.size() < needed) {
    return Status(ErrorCode::kShape,
                  "a banded system of n rows needs (kl + ku + 1) n stored "
                  "elements and a workspace of at least (2 kl + ku + 1) n");
  }
  using internal_linalg::SharesMemory;
  if (SharesMemory(rhs, band) || SharesMemory(workspace, band) ||
      SharesMemory(workspace, rhs)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the right-hand side and the workspace must share no "
                  "memory with each other or with the band");
  }
  const VectorView a = band;
  const VectorView x = rhs;
  const VectorView w = workspace;
  const index_t kl = lower_bandwidth;
  const index_t ku = upper_bandwidth;
  Result<double> outcome = ParallelReduce(
      x.space(), n == 0 ? 0 : 1, {a.elements(), x.elements(), w.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        return internal_structured::EliminateBanded(a, x, w, n, kl, ku);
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

#endif  // IMCE_FOUNDATION_LINALG_BANDED_H_
