// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The solution of a dense linear system @f$A x = b@f$ by Gaussian
 *   elimination with partial pivoting, in host memory.
 *
 * Written from the mathematics: for each column @f$k@f$ the row
 * @f$p \ge k@f$ with the largest @f$|a_{pk}|@f$ (the first of equal
 * magnitudes) is swapped into row @f$k@f$, then
 * @f$\ell_{ik} = a_{ik} / a_{kk}@f$ and
 * @f$a_{ij} \leftarrow a_{ij} - \ell_{ik} a_{kj}@f$ for @f$i, j > k@f$,
 * the same row operations being applied to @f$b@f$; back substitution
 * gives @f$x_{n-1} = b_{n-1} / a_{n-1,n-1}@f$ and
 * @f$x_i = (b_i - \sum_{j>i} a_{ij} x_j) / a_{ii}@f$. A pivot that is zero
 * or not finite stops the solve, and a solution with an element that is
 * not finite is reported, not returned as a success. Partial pivoting
 * keeps every multiplier at most 1 in magnitude; it does not make an
 * ill-conditioned system accurate, and no scaling or refinement is done.
 * Only a pivot that is exactly zero is taken as singular: a matrix that is
 * singular in exact arithmetic but whose rounded elimination leaves a
 * small nonzero pivot (for example [[1, 2, 3], [4, 5, 6], [7, 8, 9]]) is
 * solved, and the result may be large and inaccurate.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_DENSE_H_
#define IMCE_KERNELS_ALGEBRA_DENSE_H_

#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/// A dense matrix of `double`, rows by columns, in any layout.
using MatrixView = ArrayView<double, 2>;

namespace internal_algebra {

/**
 * @brief Whether two ranges of memory, given by their first element and
 *   their span in elements, share an address.
 * @param[in] a The first element of one range.
 * @param[in] a_span Elements from the first to one past the last of `a`.
 * @param[in] b The first element of the other range.
 * @param[in] b_span Elements from the first to one past the last of `b`.
 * @return `true` when both ranges are non-empty and intersect.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Intersect(const double* a, extent_t a_span,
                                    const double* b, extent_t b_span) noexcept {
  if (a_span == 0 || b_span == 0) {
    return false;
  }
  // Compared as integers: the ranges may belong to different allocations.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  const auto a_end =
      a_begin + (static_cast<std::uintptr_t>(a_span) * sizeof(double));
  const auto b_end =
      b_begin + (static_cast<std::uintptr_t>(b_span) * sizeof(double));
  return a_begin < b_end && b_begin < a_end;
}

}  // namespace internal_algebra

/**
 * @brief Solves @f$A x = b@f$ for a square `matrix` @f$A@f$, overwriting
 *   `rhs` (@f$b@f$) with @f$x@f$ and `matrix` with its factors.
 *
 * Runs on the calling thread and completes before it returns. With
 * @f$n@f$ = `rhs.size()`, `matrix` is @f$n \times n@f$ (extent 0 rows,
 * extent 1 columns) and may have any strides; `rhs` and `matrix` must not
 * share memory. On success `matrix` holds the unit lower factor below its
 * diagonal and the upper factor on and above it, both of the row-permuted
 * @f$A@f$; on ErrorCode::kNumerical `matrix` and `rhs` are unspecified;
 * on the checks before it, both are unchanged and `work` is not updated.
 * An empty system (@f$n = 0@f$) is solved.
 * @param[in,out] matrix @f$A@f$ on entry, its factors on success.
 * @param[in,out] rhs @f$b@f$ on entry, @f$x@f$ on success.
 * @param[in,out] work Gains one linear solve of @f$n@f$ unknowns once the
 *   checks pass, whatever the outcome.
 * @retval ErrorCode::kOk @f$x@f$ is in `rhs`.
 * @retval ErrorCode::kShape `matrix` is not @f$n \times n@f$.
 * @retval ErrorCode::kMemoryAccess `matrix` or `rhs` is not in host
 *   memory.
 * @retval ErrorCode::kInvalidArgument `matrix` and `rhs` share memory.
 * @retval ErrorCode::kNumerical a pivot is zero or not finite (the matrix
 *   is singular to working precision, or holds a value that is not
 *   finite), or an element of @f$x@f$ is not finite.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status SolveDense(const MatrixView& matrix,
                                       const VectorView& rhs,
                                       AlgebraWork& work) noexcept {
  const extent_t n = rhs.size();
  if (matrix.extent(0) != n || matrix.extent(1) != n) {
    return Status(ErrorCode::kShape,
                  "the matrix must be square with as many rows as the "
                  "right-hand side has elements");
  }
  if (matrix.space() != MemorySpace::kHost ||
      rhs.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "SolveDense works in host memory; copy the system to the "
                  "host");
  }
  if (internal_algebra::Intersect(matrix.data(),
                                  matrix.layout().required_span(), rhs.data(),
                                  rhs.layout().required_span())) {
    return Status(ErrorCode::kInvalidArgument,
                  "the matrix and the right-hand side share memory");
  }
  ++work.linear_solves;
  work.linear_unknowns += n;
  const MatrixView& a = matrix;
  const VectorView& b = rhs;
  for (index_t k = 0; k < n; ++k) {
    index_t pivot_row = k;
    double largest = std::fabs(a(k, k));
    for (index_t i = k + 1; i < n; ++i) {
      const double magnitude = std::fabs(a(i, k));
      if (magnitude > largest) {
        largest = magnitude;
        pivot_row = i;
      }
    }
    // A NaN in the column never compares larger, so the pivot is checked
    // as well as the column below it.
    for (index_t i = k; i < n; ++i) {
      if (!std::isfinite(a(i, k))) {
        return Status(ErrorCode::kNumerical,
                      "the matrix holds a value that is not finite");
      }
    }
    if (largest == 0.0) {
      return Status(ErrorCode::kNumerical,
                    "the matrix is singular to working precision (a zero "
                    "pivot)");
    }
    if (pivot_row != k) {
      for (index_t j = 0; j < n; ++j) {
        std::swap(a(k, j), a(pivot_row, j));
      }
      std::swap(b(k), b(pivot_row));
    }
    const double pivot = a(k, k);
    for (index_t i = k + 1; i < n; ++i) {
      const double multiplier = a(i, k) / pivot;
      a(i, k) = multiplier;
      for (index_t j = k + 1; j < n; ++j) {
        a(i, j) -= multiplier * a(k, j);
      }
      b(i) -= multiplier * b(k);
    }
  }
  for (index_t i = n - 1; i >= 0; --i) {
    double sum = b(i);
    for (index_t j = i + 1; j < n; ++j) {
      sum -= a(i, j) * b(j);
    }
    b(i) = sum / a(i, i);
    if (!std::isfinite(b(i))) {
      return Status(ErrorCode::kNumerical,
                    "an element of the solution is not finite");
    }
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_DENSE_H_
