// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The optional cuSPARSE provider of foundation.sparse (ADR 0016):
 *   the product of a CSR matrix with a vector (CusparseMv()) and with a
 *   dense matrix (CusparseMm()) and the solution of a sparse triangular
 *   system (CusparseTriangularSolve()) on the device, through the generic
 *   API of cuSPARSE, with the arguments and results of SparseMv(),
 *   SparseMm() and SparseTriangularSolve() of sparse_blas.h.
 *
 * **Provider.** The provider is built with the CMake option
 * `IMCE_WITH_CUSPARSE` (OFF by default; it needs the CUDA build,
 * `IMCE_RUNTIME_CUDA`). CusparseProviderBuilt() tells whether it was built.
 * sparse_blas.h is unchanged: its routines always run the IMCE kernels, and
 * a caller chooses the provider by calling the routines of this file
 * instead. They are separate routines and not a selection inside
 * sparse_blas.h.
 *
 * **Conventions.** As in sparse_blas.h: a product returns at once, leaving
 * its output unchanged, when the output is empty or when
 * @f$\alpha = 0@f$ and @f$\beta = 1@f$; otherwise the output is first set
 * to @f$\beta y@f$ (to zero, without reading it, when @f$\beta = 0@f$),
 * and the matrix and @f$x@f$ (or @f$B@f$) are not read when
 * @f$\alpha = 0@f$ or when the matrix stores no entry or has no column.
 * A triangular solve uses the given triangle and diagonal; stored entries
 * of the other triangle, and the stored diagonal of a unit diagonal, are
 * not used. cuSPARSE chooses the order of the operations, so the results
 * may differ from those of sparse_blas.h in the last bits.
 *
 * **Stated bound.** The bound of sparse_blas.h (products: each element
 * within @f$\gamma_{k_r + 6}@f$ of its exact value relative to
 * @f$|\alpha| \sum_j |a_{rj}| |x_j| + |\beta| |y_r|@f$; triangular solve:
 * componentwise residual within @f$\gamma_{k_r + 10}@f$), under the same
 * conditions. It holds for any order of the sums, which is what cuSPARSE
 * may change. So a result of this file and one of sparse_blas.h differ by
 * at most twice the product bound, and two solutions by at most
 * @f$|T^{-1}|@f$ times the sum of their residual bounds.
 *
 * **Operands.** Every operand is on the device. A vector must be
 * contiguous (stride 1, unless it has at most one element). A dense matrix
 * must be column-major (stride 1 down a column and a leading dimension of
 * at least the number of rows) or row-major (stride 1 along a row and a
 * leading dimension of at least the number of columns); the stride of a
 * dimension of extent 1 is not used, and a matrix without elements has
 * both orders. In CusparseMm() both dense matrices must have one common
 * order (column-major when both have both).
 *
 * **Refusals.** Each routine first makes the checks of sparse_blas.h,
 * with the same errors (ErrorCode::kInvalidArgument for an option outside
 * its enumerators, an operand written that shares memory with another, or
 * a row of the triangle without a stored diagonal entry under a non-unit
 * diagonal; ErrorCode::kShape; ErrorCode::kMemoryAccess for operands in
 * different spaces; ErrorCode::kUnavailable for device operands without
 * the device), then refuses with ErrorCode::kInvalidArgument a layout the
 * paragraph above excludes, with ErrorCode::kUnavailable any call when the
 * provider was not built, and with ErrorCode::kMemoryAccess host operands.
 * A refusal writes nothing. A failure cuSPARSE or the CUDA runtime reports
 * gives ErrorCode::kProvider (ErrorCode::kAllocation for its memory). A
 * triangular solve does not test for singularity.
 *
 * **Completion.** Every routine completes its device work before it
 * returns: work earlier submitted on the default stream (as by
 * sparse_blas.h) is ordered before it, and it waits for the device at the
 * end.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_SPARSE_SPARSE_CUSPARSE_H_
#define IMCE_FOUNDATION_SPARSE_SPARSE_CUSPARSE_H_

#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"

namespace imce {

/**
 * @brief Whether the cuSPARSE provider was built (`IMCE_WITH_CUSPARSE`).
 * @return `true` in a build with the provider.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool CusparseProviderBuilt() noexcept;

/**
 * @brief The product @f$y \leftarrow \alpha A x + \beta y@f$ of an
 *   @f$m \times n@f$ CSR matrix with a vector, by cuSPARSE (cusparseSpMV);
 *   see the file.
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, on the device.
 * @param[in] x @f$x@f$, of @f$n@f$ contiguous elements, on the device.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$m@f$ contiguous elements, on the device.
 * @return OK once the product is complete, or the refusal described in the
 *   file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Status CusparseMv(
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    const std::type_identity_t<ReadOnlyArrayView<T, 1>>& x,
    std::type_identity_t<T> beta, const ArrayView<T, 1>& y) noexcept;

/**
 * @brief The product @f$C \leftarrow \alpha A B + \beta C@f$ of an
 *   @f$m \times n@f$ CSR matrix with a dense @f$n \times p@f$ matrix, by
 *   cuSPARSE (cusparseSpMM); see the file.
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, on the device.
 * @param[in] b @f$B@f$, @f$n \times p@f$, on the device.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$m \times p@f$ in the order of @f$B@f$, on
 *   the device.
 * @return OK once the product is complete, or the refusal described in the
 *   file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Status CusparseMm(
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    const std::type_identity_t<ReadOnlyArrayView<T, 2>>& b,
    std::type_identity_t<T> beta, const ArrayView<T, 2>& c) noexcept;

/**
 * @brief Solves @f$T x = \alpha b@f$ for @f$x@f$, @f$T@f$ the given
 *   triangle of a square CSR matrix with the given diagonal, by cuSPARSE
 *   (cusparseSpSV); see the file.
 * @tparam T A SparseScalar.
 * @param[in] triangle Which triangle of @f$A@f$ is @f$T@f$.
 * @param[in] diagonal The diagonal of @f$T@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, @f$n \times n@f$, on the device.
 * @param[in] b @f$b@f$, of @f$n@f$ contiguous elements, on the device.
 * @param[out] x @f$x@f$, of @f$n@f$ contiguous elements, on the device;
 *   unchanged on a refusal.
 * @return OK once the solve is complete, or the refusal described in the
 *   file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Status CusparseTriangularSolve(
    SparseTriangle triangle, SparseDiagonal diagonal,
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    const std::type_identity_t<ReadOnlyArrayView<T, 1>>& b,
    const ArrayView<T, 1>& x) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_SPARSE_SPARSE_CUSPARSE_H_
