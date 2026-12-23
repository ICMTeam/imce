// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a block-tridiagonal system @f$A x = d@f$ by block
 *   Gaussian elimination, each diagonal block factorised with partial
 *   pivoting, in any memory space.
 *
 * Written from the mathematics. @f$A@f$ has @f$N@f$ block rows of square
 * blocks of size @f$m@f$: block row @f$i@f$ holds @f$A_{i-1}@f$ (left of the
 * diagonal, @f$i \ge 1@f$), @f$B_i@f$ and @f$C_i@f$ (right of the diagonal,
 * @f$i \le N-2@f$), and @f$x@f$ and @f$d@f$ are split into blocks
 * @f$x_i@f$, @f$d_i@f$ of @f$m@f$ elements. Each block is stored row by
 * row: element @f$(r, c)@f$ of block @f$k@f$ of `lower`, `diagonal` or
 * `upper` is element @f$k m^2 + r m + c@f$, and element @f$r@f$ of
 * @f$d_i@f$ is element @f$i m + r@f$ of `rhs`. The forward sweep forms the
 * Schur complements @f$S_0 = B_0@f$,
 * @f$S_i = B_i - A_{i-1} W_{i-1}@f$, and solves
 * @f$S_i [W_i \; y_i] = [C_i \; d_i - A_{i-1} y_{i-1}]@f$ by Gaussian
 * elimination with partial pivoting within @f$S_i@f$ (the first element of
 * largest magnitude in the column); the back substitution gives
 * @f$x_{N-1} = y_{N-1}@f$ and @f$x_i = y_i - W_i x_{i+1}@f$. Rows are
 * interchanged only within a block, never between blocks: the method is
 * stable for matrices that are, for example, block diagonally dominant or
 * symmetric positive definite, and stops at the first pivot of an
 * @f$S_i@f$ that is zero or not finite even when @f$A@f$ is regular. A
 * solution with an element that is not finite is reported. No scaling is
 * done: an intermediate value that underflows or overflows at the edges of
 * the range of `double` may cost accuracy.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLOCK_TRIDIAGONAL_H_
#define IMCE_FOUNDATION_LINALG_BLOCK_TRIDIAGONAL_H_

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
 * @brief The blocks and sizes of one block-tridiagonal elimination.
 * @ingroup imce_foundation
 */
struct BlockSystem {
  VectorView lower;     ///< @f$A_i@f$, row by row.
  VectorView diagonal;  ///< @f$B_i@f$, row by row.
  VectorView upper;     ///< @f$C_i@f$, row by row.
  VectorView x;         ///< @f$d@f$ on entry, @f$x@f$ on success.
  VectorView w;         ///< @f$W_i@f$, then the augmented block.
  index_t m;            ///< The block size.
  index_t blocks;       ///< @f$N@f$, the number of block rows.
};

/**
 * @brief Writes the augmented block @f$[S_i \; C_i \; d_i - A_{i-1}
 *   y_{i-1}]@f$ of block row `i` (without @f$C_i@f$ for the last one) into
 *   the workspace after the @f$W@f$ blocks, @f$2m+1@f$ elements per row.
 * @param[in] s The system.
 * @param[in] i The block row.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline void FormAugmented(const BlockSystem& s,
                                           index_t i) noexcept {
  const index_t m = s.m;
  const index_t mm = m * m;
  const index_t base = (s.blocks - 1) * mm;
  const index_t width = (2 * m) + 1;
  const bool last = i == s.blocks - 1;
  for (index_t r = 0; r < m; ++r) {
    for (index_t c = 0; c < m; ++c) {
      double value = s.diagonal.AtLinear((i * mm) + (r * m) + c);
      if (i > 0) {
        for (index_t k = 0; k < m; ++k) {
          value -= s.lower.AtLinear(((i - 1) * mm) + (r * m) + k) *
                   s.w.AtLinear(((i - 1) * mm) + (k * m) + c);
        }
      }
      s.w.AtLinear(base + (r * width) + c) = value;
      if (!last) {
        s.w.AtLinear(base + (r * width) + m + c) =
            s.upper.AtLinear((i * mm) + (r * m) + c);
      }
    }
    double value = s.x.AtLinear((i * m) + r);
    if (i > 0) {
      for (index_t k = 0; k < m; ++k) {
        value -= s.lower.AtLinear(((i - 1) * mm) + (r * m) + k) *
                 s.x.AtLinear(((i - 1) * m) + k);
      }
    }
    s.w.AtLinear(base + (r * width) + (2 * m)) = value;
  }
}

/**
 * @brief Solves @f$S_i [W_i \; y_i] = [C_i \; \cdot]@f$ in the augmented
 *   block of block row `i` by Gaussian elimination with partial pivoting
 *   and stores @f$W_i@f$ (not for the last block row) and @f$y_i@f$.
 * @param[in] s The system, its augmented block formed by FormAugmented().
 * @param[in] i The block row.
 * @return `true`, or `false` when a pivot is zero or not finite.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline bool SolveAugmented(const BlockSystem& s,
                                            index_t i) noexcept {
  const index_t m = s.m;
  const index_t base = (s.blocks - 1) * m * m;
  const index_t width = (2 * m) + 1;
  const index_t first = i == s.blocks - 1 ? 2 * m : m;  // first column used
  const auto at = [&](index_t r, index_t c) -> double& {
    return s.w.AtLinear(base + (r * width) + c);
  };
  // The columns of the elimination: 0 to m - 1, then first to 2m.
  const auto next = [&](index_t c) { return c == m - 1 ? first : c + 1; };
  for (index_t j = 0; j < m; ++j) {
    index_t p = j;
    double largest = Magnitude(at(j, j));
    for (index_t r = j + 1; r < m; ++r) {
      if (Magnitude(at(r, j)) > largest) {
        largest = Magnitude(at(r, j));
        p = r;
      }
    }
    if (!IsUsablePivot(at(p, j))) {
      return false;
    }
    for (index_t c = j; c <= 2 * m; c = next(c)) {
      const double swapped = at(j, c);
      at(j, c) = at(p, c);
      at(p, c) = swapped;
    }
    for (index_t r = j + 1; r < m; ++r) {
      const double multiplier = at(r, j) / at(j, j);
      for (index_t c = next(j); c <= 2 * m; c = next(c)) {
        at(r, c) -= multiplier * at(j, c);
      }
    }
  }
  for (index_t c = first; c <= 2 * m; ++c) {
    for (index_t r = m - 1; r >= 0; --r) {
      double sum = at(r, c);
      for (index_t k = r + 1; k < m; ++k) {
        sum -= at(r, k) * at(k, c);
      }
      at(r, c) = sum / at(r, r);
      if (c < 2 * m) {
        s.w.AtLinear((i * m * m) + (r * m) + (c - m)) = at(r, c);
      } else {
        s.x.AtLinear((i * m) + r) = at(r, c);
      }
    }
  }
  return true;
}

/**
 * @brief The block-tridiagonal elimination as one sequential work item.
 * @param[in] s The system.
 * @return kSolved, kBadPivot or kNotFinite.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double EliminateBlockTridiagonal(
    const BlockSystem& s) noexcept {
  const index_t m = s.m;
  for (index_t i = 0; i < s.blocks; ++i) {
    FormAugmented(s, i);
    if (!SolveAugmented(s, i)) {
      return kBadPivot;
    }
  }
  bool finite = true;
  for (index_t r = 0; r < m; ++r) {
    finite = finite && IsFinite(s.x.AtLinear(((s.blocks - 1) * m) + r));
  }
  for (index_t i = s.blocks - 2; i >= 0; --i) {
    for (index_t r = 0; r < m; ++r) {
      double sum = s.x.AtLinear((i * m) + r);
      for (index_t c = 0; c < m; ++c) {
        sum -= s.w.AtLinear((i * m * m) + (r * m) + c) *
               s.x.AtLinear(((i + 1) * m) + c);
      }
      s.x.AtLinear((i * m) + r) = sum;
      finite = finite && IsFinite(sum);
    }
  }
  return finite ? kSolved : kNotFinite;
}

}  // namespace internal_structured

/**
 * @brief Solves @f$A x = d@f$ for the block-tridiagonal @f$A@f$ of
 *   `lower`, `diagonal` and `upper` with blocks of size @f$m@f$ =
 *   `block_size`, overwriting `rhs` (@f$d@f$) with @f$x@f$, in the space of
 *   the vectors, by one sequential pass (one work item).
 *
 * Completes before it returns. With @f$N@f$ = `diagonal.size()` /
 * @f$m^2@f$ block rows (`diagonal.size()` a multiple of @f$m^2@f$),
 * `lower` and `upper` hold @f$\max(N-1, 0)\, m^2@f$ elements, `rhs`
 * @f$N m@f$ and `workspace` at least @f$(N-1) m^2 + m (2m+1)@f$ (any size
 * when @f$N = 0@f$); the blocks are stored as in the file description.
 * `rhs` and `workspace` must share no memory with each other or with the
 * blocks; the blocks may share memory among themselves. On
 * ErrorCode::kNumerical the contents of `rhs` and `workspace` are
 * unspecified; on the checks before it, they are unchanged.
 * @param[in] block_size @f$m \ge 1@f$.
 * @param[in] lower @f$A_0, \dots, A_{N-2}@f$ (read only).
 * @param[in] diagonal @f$B_0, \dots, B_{N-1}@f$ (read only).
 * @param[in] upper @f$C_0, \dots, C_{N-2}@f$ (read only).
 * @param[in,out] rhs @f$d@f$ on entry, @f$x@f$ on success.
 * @param[out] workspace At least @f$(N-1) m^2 + m (2m+1)@f$ elements.
 * @return Status::Ok(); ErrorCode::kInvalidArgument when `block_size` is
 *   not positive, or when `rhs` or `workspace` shares memory with another
 *   argument; ErrorCode::kOverflow when @f$m (2m+1)@f$ does not fit
 *   `extent_t`; ErrorCode::kShape when a size is not as above;
 *   ErrorCode::kMemoryAccess when the vectors are not all in the space of
 *   `diagonal`; ErrorCode::kNumerical when a pivot of a Schur complement
 *   is zero or not finite or an element of the computed solution is not
 *   finite; otherwise the failures of ParallelReduce
 *   (ErrorCode::kUnavailable for device vectors without the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SolveBlockTridiagonal(
    extent_t block_size, const VectorView& lower, const VectorView& diagonal,
    const VectorView& upper, const VectorView& rhs,
    const VectorView& workspace) noexcept {
  if (block_size < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "the block size must be positive");
  }
  using internal_linalg::AddExtents;
  using internal_linalg::MultiplyExtents;
  const extent_t m = block_size;
  extent_t mm = 0;
  extent_t augmented = 0;
  // When m^2 fits, 2m + 1 fits too.
  if (!MultiplyExtents(m, m, mm) ||
      !MultiplyExtents(m, (2 * m) + 1, augmented)) {
    return Status(ErrorCode::kOverflow,
                  "the blocks of size m need more than extent_t elements");
  }
  const extent_t blocks = diagonal.size() / mm;
  const extent_t off = blocks == 0 ? 0 : (blocks - 1) * mm;
  extent_t needed = 0;
  if (diagonal.size() % mm != 0 || lower.size() != off || upper.size() != off ||
      rhs.size() != blocks * m ||
      (blocks != 0 &&
       (!AddExtents(off, augmented, needed) || workspace.size() < needed))) {
    return Status(ErrorCode::kShape,
                  "a block-tridiagonal system of N block rows of size m "
                  "needs N m^2 diagonal and (N - 1) m^2 lower and upper "
                  "elements, a right-hand side of N m and a workspace of at "
                  "least (N - 1) m^2 + m (2m + 1)");
  }
  using internal_linalg::SharesMemory;
  if (SharesMemory(rhs, lower) || SharesMemory(rhs, diagonal) ||
      SharesMemory(rhs, upper) || SharesMemory(workspace, lower) ||
      SharesMemory(workspace, diagonal) || SharesMemory(workspace, upper) ||
      SharesMemory(workspace, rhs)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the right-hand side and the workspace must share no "
                  "memory with each other or with the blocks");
  }
  const internal_structured::BlockSystem system{lower,     diagonal, upper, rhs,
                                                workspace, m,        blocks};
  Result<double> outcome = ParallelReduce(
      diagonal.space(), blocks == 0 ? 0 : 1,
      {lower.elements(), diagonal.elements(), upper.elements(), rhs.elements(),
       workspace.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        return internal_structured::EliminateBlockTridiagonal(system);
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

#endif  // IMCE_FOUNDATION_LINALG_BLOCK_TRIDIAGONAL_H_
