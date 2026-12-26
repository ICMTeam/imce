// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Dense factorisations of foundation.linalg: LU with partial
 *   pivoting, Cholesky, LDLT (Bunch–Kaufman), Householder QR and QR with
 *   column pivoting, least squares, the singular value decomposition,
 *   symmetric and general eigenvalues, the determinant and the inverse,
 *   with optional LAPACK and cuSOLVER providers (ADR 0016).
 *
 * **Scalars.** `float` and `double` (FactorScalar).
 *
 * **Matrices.** A matrix is a rank-2 view stored by columns, as in
 * blas_options.h: stride 1 down a column and a leading dimension of at
 * least the number of rows; any other layout is refused with
 * ErrorCode::kInvalidArgument. Vectors are rank-1 views of any stride.
 * Symmetric matrices are read from their lower triangle only (the diagonal
 * included); the strict upper triangle is neither read nor written, except
 * by SymmetricEigen() with eigenvectors, which returns them in the whole
 * matrix.
 *
 * **Output formats.** The factors are stored as Reference LAPACK 3.12
 * stores them, with indices from 0: LuFactor() as xGETRF (`pivots[k]` is
 * the row interchanged with row `k`), CholeskyFactor() as xPOTRF with
 * UPLO = 'L', LdltFactor() as xSYTRF with UPLO = 'L' (a 1 x 1 block at `k`
 * has `pivots[k] = p >= 0`, the row interchanged with row `k`; a 2 x 2
 * block at `k, k+1` has `pivots[k] = pivots[k+1] = -(p+1)`, `p` the row
 * interchanged with row `k+1`), QrFactor() as xGEQRF and QrPivotedFactor()
 * as xGEQP3 (`permutation[j]` is the column of A that became column `j` of
 * AP). The factors of either provider can therefore be passed to the solve
 * routines of the other.
 *
 * **Singular and indefinite input.** With @f$u@f$ the unit roundoff of the
 * type (`epsilon / 2`), @f$n@f$ the larger extent and @f$s@f$ the largest
 * magnitude of the elements read, the routines report, with
 * ErrorCode::kNumerical, a factor whose pivot is at most the threshold
 * @f$\tau = n\,u\,s@f$ (and every non-empty matrix with @f$s = 0@f$):
 * LuFactor(), Determinant() and Inverse() an LU factor with an element
 * that is not finite, a diagonal element of U with
 * @f$|u_{kk}| \le n\,u\max(s, g)@f$ (@f$g@f$ the largest magnitude in
 * U), or a reciprocal condition number
 * @f$1 / (\|A\|_1 \|X\|_1) \le n\,u\,\rho@f$, with @f$X@f$ the
 * inverse computed from the factor and @f$\rho = \max(1, g / s)@f$ the
 * growth (so a factor whose backward error @f$n\,u\,\rho\,\|A\|@f$
 * leaves no correct digit in a solution is reported, and a matrix whose
 * last pivot is lost to rounding); CholeskyFactor() a pivot
 * @f$d_k = a_{kk} - \sum_{j<k} l_{kj}^2 \le \tau@f$ (an indefinite or
 * semidefinite matrix); LdltFactor() a block of D whose eigenvalue of
 * least magnitude is at most @f$\tau@f$ in magnitude; LeastSquares() a
 * diagonal element of R (or L) with @f$|r_{kk}| \le \tau@f$ (a matrix
 * without full rank). This is a test of the computed factor: a matrix
 * that is singular in exact arithmetic is reported when rounding leaves a
 * pivot at or below the threshold, which holds for the common cases but
 * is not guaranteed for every singular matrix. When a factorisation is
 * reported, its output holds the factor computed so far and is not a
 * result. A solution, least-squares solution or inverse of an accepted
 * factor that is not finite (it overflows) is reported with
 * ErrorCode::kNumerical. An input element that is not finite is refused
 * with ErrorCode::kInvalidArgument before any write.
 *
 * **Accuracy.** The routines are backward stable (Higham, Accuracy and
 * Stability of Numerical Algorithms, 2nd ed., chapters 9, 10, 11, 19 and
 * 20): the computed factors are exact factors of a matrix within a small
 * multiple of @f$n\,u\,\|A\|@f$ of A; for LU with the growth @f$\rho@f$
 * that the singular report bounds: a solution of LuSolve() satisfies
 * @f$\|b - A x\|_F \le 2\,\gamma_{3n}\,\| |L| |U| \|_F\,\|x\|_F@f$
 * (Theorem 9.4 holds for @f$P A = L U@f$ componentwise and no permutation
 * changes a Frobenius norm; the factor 2 allows for underflow, which within
 * the numeric domain loses less than a multiple of the smallest subnormal
 * number per element), and the iterations (the singular
 * value decomposition and the symmetric eigenvalues by one-sided and
 * two-sided Jacobi, the general eigenvalues by the Francis double-shift QR
 * iteration on the Hessenberg form) stop on a relative criterion of the
 * order of @f$u@f$ or report ErrorCode::kNumerical after a bounded number
 * of sweeps or iterations. Within the numeric domain of docs/OS.md
 * (elements zero or of magnitude in @f$[2^{-500}, 2^{500}]@f$ in double,
 * @f$[2^{-60}, 2^{60}]@f$ in float) the IMCE implementation scales the
 * matrix by a power of two before the iterations and the norms, so the
 * intermediate quantities neither overflow nor underflow harmfully; a
 * column that the one-sided Jacobi rotations leave entirely below the
 * smallest normal number of the scaled matrix is set to zero (a change far
 * below @f$u\,\|A\|@f$), so its singular value is zero and its singular
 * vectors are completed to an orthonormal set.
 *
 * **Spaces and providers.** Every operand of a call is in one memory space
 * (operands in different spaces are refused with
 * ErrorCode::kMemoryAccess). Host calls run the IMCE implementation, or
 * LAPACK when it is built in (`IMCE_WITH_LAPACK`, OFF by default) and
 * selected; LAPACK serves every routine, through its 32-bit integer
 * interface (extents and leading dimensions above `INT_MAX` are refused
 * with ErrorCode::kOverflow before any write). Device operands are accepted
 * only by the cuSOLVER provider (`IMCE_WITH_CUSOLVER`, OFF by default, CUDA
 * build), for LuFactor(), LuSolve(), CholeskyFactor(), CholeskySolve(),
 * QrFactor(), QrApplyQ(), SingularValues() and Svd() with at least as
 * many rows as columns, and SymmetricEigen(); the other routines refuse
 * device operands with ErrorCode::kUnsupported, and without cuSOLVER every
 * routine refuses them with ErrorCode::kUnavailable (the IMCE
 * implementation runs on the host; Copy() moves the data). A device call
 * completes before it returns. The tests of the singular threshold and of
 * the input are applied by the IMCE code to the factors of every provider,
 * so the reports agree between providers except where a pivot lies within
 * rounding of the threshold. A provider failure is reported with
 * ErrorCode::kProvider; a buffer that cannot be allocated with
 * ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_DENSE_FACTOR_H_
#define IMCE_FOUNDATION_LINALG_DENSE_FACTOR_H_

#include <concepts>
#include <cstdint>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief The scalar types of the dense factorisations: `float` and
 *   `double`.
 * @ingroup imce_foundation
 */
template <class T>
concept FactorScalar = std::same_as<T, float> || std::same_as<T, double>;

/**
 * @brief The implementations of the dense factorisations (ADR 0016).
 * @ingroup imce_foundation
 */
enum class FactorProvider : std::uint8_t {
  kImce,      ///< IMCE's own, on the host (always built).
  kLapack,    ///< LAPACK on the host, built with `IMCE_WITH_LAPACK`.
  kCusolver,  ///< cuSOLVER on the device, built with `IMCE_WITH_CUSOLVER`.
};

/**
 * @brief Whether the right-hand side of QrApplyQ() is multiplied by
 *   @f$Q@f$ or by @f$Q^T@f$.
 * @ingroup imce_foundation
 */
enum class QrOperation : std::uint8_t {
  kQ,           ///< @f$C \leftarrow Q C@f$.
  kQTranspose,  ///< @f$C \leftarrow Q^T C@f$.
};

/**
 * @brief Whether SymmetricEigen() computes the eigenvectors.
 * @ingroup imce_foundation
 */
enum class EigenVectors : std::uint8_t {
  kNo,   ///< The eigenvalues only; the matrix is overwritten.
  kYes,  ///< The eigenvalues and orthonormal eigenvectors.
};

/**
 * @brief Whether a provider is built in.
 * @param[in] provider The provider.
 * @return `true` for FactorProvider::kImce, for FactorProvider::kLapack in
 *   a build with `IMCE_WITH_LAPACK` and for FactorProvider::kCusolver in a
 *   build with `IMCE_WITH_CUSOLVER`; `false` otherwise.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool FactorProviderBuilt(FactorProvider provider) noexcept;

/**
 * @brief Selects, for the process, the provider of the calls whose
 *   operands are in `space`: a call reads the selection once, before its
 *   work.
 * @param[in] space MemorySpace::kHost (FactorProvider::kImce or
 *   FactorProvider::kLapack) or MemorySpace::kDevice
 *   (FactorProvider::kCusolver, or FactorProvider::kImce, which leaves
 *   device operands refused with ErrorCode::kUnavailable).
 * @param[in] provider The provider.
 * @return OK; ErrorCode::kInvalidArgument for a space or provider outside
 *   the enumerators or a provider that does not serve `space`;
 *   ErrorCode::kUnavailable for a provider not built in. The selection is
 *   unchanged after a refusal.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
Status SelectFactorProvider(MemorySpace space,
                            FactorProvider provider) noexcept;

/**
 * @brief The selected provider of the calls whose operands are in `space`.
 * @param[in] space The space.
 * @return For the host, FactorProvider::kLapack when it is built in and
 *   was not deselected, otherwise FactorProvider::kImce; for the device,
 *   FactorProvider::kCusolver when it is built in and was not deselected,
 *   otherwise FactorProvider::kImce.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] FactorProvider SelectedFactorProvider(MemorySpace space) noexcept;

/**
 * @brief xGETRF: @f$P A = L U@f$ of a square matrix with partial pivoting
 *   (the largest magnitude in the column, the first of equal ones).
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; on return L (unit diagonal,
 *   not stored) below the diagonal and U on and above it.
 * @param[out] pivots @f$n@f$ elements: the row interchanged with row `k` at
 *   step `k`.
 * @return OK; ErrorCode::kNumerical for a pivot @f$|u_{kk}| \le \tau@f$
 *   (the factor is still written); the refusals of the file description;
 *   ErrorCode::kShape for a matrix that is not square or pivots of another
 *   size; ErrorCode::kInvalidArgument for pivots that share memory with
 *   `a`.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status LuFactor(const ArrayView<T, 2>& a,
                const ArrayView<index_t, 1>& pivots) noexcept;

/**
 * @brief xGETRS: solves @f$A X = B@f$ from the factor of LuFactor().
 * @tparam T A FactorScalar.
 * @param[in] lu The factor, @f$n \times n@f$.
 * @param[in] pivots Its pivots, @f$n@f$ elements in @f$[k, n)@f$ at `k`.
 * @param[in,out] b @f$B@f$, @f$n \times r@f$; on return @f$X@f$.
 * @return OK; ErrorCode::kShape for extents that do not agree;
 *   ErrorCode::kInvalidArgument for a pivot outside its range or `b`
 *   sharing memory with another operand; the refusals of the file
 *   description. The factor is not tested for singularity here.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status LuSolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& lu,
               const ReadOnlyArrayView<index_t, 1>& pivots,
               const ArrayView<T, 2>& b) noexcept;

/**
 * @brief xPOTRF (lower): @f$A = L L^T@f$ of a symmetric positive definite
 *   matrix, read from its lower triangle.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; on return L in the lower
 *   triangle (the strict upper triangle untouched).
 * @return OK; ErrorCode::kNumerical for a pivot @f$d_k \le \tau@f$ (not
 *   positive definite; the lower triangle then holds the columns computed
 *   before it); ErrorCode::kShape for a matrix that is not square; the
 *   refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status CholeskyFactor(const ArrayView<T, 2>& a) noexcept;

/**
 * @brief xPOTRS (lower): solves @f$A X = B@f$ from the factor of
 *   CholeskyFactor().
 * @tparam T A FactorScalar.
 * @param[in] l The factor, @f$n \times n@f$ (its lower triangle is read).
 * @param[in,out] b @f$B@f$, @f$n \times r@f$; on return @f$X@f$.
 * @return OK; ErrorCode::kShape for extents that do not agree;
 *   ErrorCode::kInvalidArgument for `b` sharing memory with `l`; the
 *   refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status CholeskySolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& l,
                     const ArrayView<T, 2>& b) noexcept;

/**
 * @brief xSYTRF (lower): @f$P A P^T = L D L^T@f$ of a symmetric matrix,
 *   read from its lower triangle, with the Bunch–Kaufman pivoting of
 *   Reference LAPACK (1 x 1 and 2 x 2 blocks in D, @f$\alpha =
 *   (1 + \sqrt{17})/8@f$).
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; on return D and the
 *   multipliers of L in the lower triangle as xSYTRF stores them.
 * @param[out] pivots @f$n@f$ elements as described in the file.
 * @return OK; ErrorCode::kNumerical for a block of D with an eigenvalue of
 *   magnitude at most @f$\tau@f$ (the factor is still written); the
 *   refusals of LuFactor() and of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status LdltFactor(const ArrayView<T, 2>& a,
                  const ArrayView<index_t, 1>& pivots) noexcept;

/**
 * @brief xSYTRS (lower): solves @f$A X = B@f$ from the factor of
 *   LdltFactor().
 * @tparam T A FactorScalar.
 * @param[in] ldl The factor, @f$n \times n@f$.
 * @param[in] pivots Its pivots.
 * @param[in,out] b @f$B@f$, @f$n \times r@f$; on return @f$X@f$.
 * @return OK; ErrorCode::kShape for extents that do not agree;
 *   ErrorCode::kInvalidArgument for pivots that do not describe blocks as
 *   the file states, or `b` sharing memory with another operand; the
 *   refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status LdltSolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& ldl,
                 const ReadOnlyArrayView<index_t, 1>& pivots,
                 const ArrayView<T, 2>& b) noexcept;

/**
 * @brief xGEQRF: @f$A = Q R@f$ by Householder reflections @f$H_k = I -
 *   \tau_k v_k v_k^T@f$, @f$Q = H_0 H_1 \cdots H_{k-1}@f$,
 *   @f$k = \min(m, n)@f$.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$; on return R on and above
 *   the diagonal and the vectors @f$v_k@f$ (first element 1, not stored)
 *   below it.
 * @param[out] tau @f$\min(m, n)@f$ elements, the @f$\tau_k@f$.
 * @return OK; ErrorCode::kShape for `tau` of another size;
 *   ErrorCode::kInvalidArgument for `tau` sharing memory with `a`; the
 *   refusals of the file description. No matrix is reported singular.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status QrFactor(const ArrayView<T, 2>& a, const ArrayView<T, 1>& tau) noexcept;

/**
 * @brief xGEQP3: @f$A P = Q R@f$ with column pivoting (the column of
 *   largest remaining norm, the first of equal ones), so that
 *   @f$|r_{00}| \ge |r_{11}| \ge \cdots@f$.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$; on return as for QrFactor().
 * @param[out] permutation @f$n@f$ elements: the column of A that became
 *   column `j` of @f$A P@f$.
 * @param[out] tau @f$\min(m, n)@f$ elements.
 * @return As QrFactor(); ErrorCode::kShape also for a permutation of
 *   another size, ErrorCode::kInvalidArgument for one sharing memory with
 *   another operand.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status QrPivotedFactor(const ArrayView<T, 2>& a,
                       const ArrayView<index_t, 1>& permutation,
                       const ArrayView<T, 1>& tau) noexcept;

/**
 * @brief xORMQR (left): @f$C \leftarrow Q C@f$ or @f$Q^T C@f$ with Q from
 *   QrFactor() or QrPivotedFactor().
 * @tparam T A FactorScalar.
 * @param[in] operation QrOperation::kQ or QrOperation::kQTranspose.
 * @param[in] qr The factor, @f$m \times n@f$.
 * @param[in] tau Its @f$\min(m, n)@f$ scalars.
 * @param[in,out] c @f$C@f$, @f$m \times r@f$.
 * @return OK; ErrorCode::kInvalidArgument for an operation outside the
 *   enumerators or `c` sharing memory with another operand;
 *   ErrorCode::kShape for extents that do not agree; the refusals of the
 *   file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status QrApplyQ(QrOperation operation,
                const std::type_identity_t<ReadOnlyArrayView<T, 2>>& qr,
                const std::type_identity_t<ReadOnlyArrayView<T, 1>>& tau,
                const ArrayView<T, 2>& c) noexcept;

/**
 * @brief xGELS: the least-squares solution of @f$\min \|A x - b\|_2@f$
 *   for @f$m \ge n@f$, or the solution of least norm of @f$A x = b@f$ for
 *   @f$m < n@f$, for each column of B, through QrFactor() of A (or of
 *   @f$A^T@f$).
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$; unspecified on return.
 * @param[in,out] b @f$\max(m, n) \times r@f$: B in its first @f$m@f$ rows;
 *   on return X in its first @f$n@f$ rows (the other rows unspecified).
 * @return OK; ErrorCode::kNumerical for a diagonal element of the
 *   triangular factor with @f$|r_{kk}| \le \tau@f$ (A without full rank);
 *   ErrorCode::kShape for `b` of another number of rows;
 *   ErrorCode::kInvalidArgument for `b` sharing memory with `a`; the
 *   refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status LeastSquares(const ArrayView<T, 2>& a,
                    const ArrayView<T, 2>& b) noexcept;

/**
 * @brief The singular values of A, @f$\sigma_0 \ge \sigma_1 \ge \cdots \ge
 *   0@f$.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$; overwritten.
 * @param[out] s @f$\min(m, n)@f$ elements.
 * @return OK; ErrorCode::kNumerical when the iteration does not converge;
 *   ErrorCode::kShape for `s` of another size;
 *   ErrorCode::kInvalidArgument for `s` sharing memory with `a`; the
 *   refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status SingularValues(const ArrayView<T, 2>& a,
                      const ArrayView<T, 1>& s) noexcept;

/**
 * @brief The thin singular value decomposition @f$A = U \Sigma V^T@f$,
 *   @f$k = \min(m, n)@f$, U and V with orthonormal columns.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$; overwritten.
 * @param[out] s @f$k@f$ singular values in decreasing order.
 * @param[out] u @f$U@f$, @f$m \times k@f$.
 * @param[out] vt @f$V^T@f$, @f$k \times n@f$.
 * @return As SingularValues(); also ErrorCode::kShape for `u` or `vt` of
 *   other extents and ErrorCode::kInvalidArgument for outputs that share
 *   memory with another operand.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status Svd(const ArrayView<T, 2>& a, const ArrayView<T, 1>& s,
           const ArrayView<T, 2>& u, const ArrayView<T, 2>& vt) noexcept;

/**
 * @brief The eigenvalues, in increasing order, and optionally the
 *   orthonormal eigenvectors of a symmetric matrix, read from its lower
 *   triangle.
 * @tparam T A FactorScalar.
 * @param[in] vectors Whether to compute the eigenvectors.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; on return the eigenvectors
 *   in its columns (EigenVectors::kYes, column `j` for `w[j]`), otherwise
 *   unspecified.
 * @param[out] w @f$n@f$ eigenvalues.
 * @return OK; ErrorCode::kNumerical when the iteration does not converge;
 *   ErrorCode::kInvalidArgument for an option outside the enumerators or
 *   `w` sharing memory with `a`; ErrorCode::kShape for a matrix that is not
 *   square or `w` of another size; the refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status SymmetricEigen(EigenVectors vectors, const ArrayView<T, 2>& a,
                      const ArrayView<T, 1>& w) noexcept;

/**
 * @brief The eigenvalues @f$w_r + i\,w_i@f$ of a general square matrix,
 *   through its Hessenberg form and the Francis double-shift QR iteration
 *   (no balancing). Complex eigenvalues come in conjugate pairs, the one
 *   with positive imaginary part first; the order is otherwise unspecified.
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; overwritten.
 * @param[out] wr The real parts, @f$n@f$ elements.
 * @param[out] wi The imaginary parts, @f$n@f$ elements.
 * @return OK; ErrorCode::kNumerical when an eigenvalue is not found within
 *   @f$30 n@f$ iterations; ErrorCode::kShape for extents that do not
 *   agree; ErrorCode::kInvalidArgument for outputs that share memory with
 *   another operand; the refusals of the file description.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status GeneralEigenvalues(const ArrayView<T, 2>& a, const ArrayView<T, 1>& wr,
                          const ArrayView<T, 1>& wi) noexcept;

/**
 * @brief The determinant of a square matrix, through LuFactor().
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; overwritten by its factor.
 * @param[out] pivots @f$n@f$ elements, the pivots of the factor.
 * @return The determinant (1 for @f$n = 0@f$); the reports and refusals of
 *   LuFactor(); ErrorCode::kNumerical also for a determinant whose
 *   magnitude is above the largest finite value of T or below its smallest
 *   normal value.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Result<T> Determinant(const ArrayView<T, 2>& a,
                      const ArrayView<index_t, 1>& pivots) noexcept;

/**
 * @brief The inverse of a square matrix, through LuFactor() and LuSolve().
 * @tparam T A FactorScalar.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$; overwritten by its factor.
 * @param[out] pivots @f$n@f$ elements, the pivots of the factor.
 * @param[out] inverse @f$A^{-1}@f$, @f$n \times n@f$.
 * @return OK; the reports and refusals of LuFactor() (after a report
 *   `inverse` is unspecified); ErrorCode::kShape for `inverse` of other
 *   extents; ErrorCode::kInvalidArgument for `inverse` sharing memory with
 *   another operand.
 * @ingroup imce_foundation
 */
template <FactorScalar T>
Status Inverse(const ArrayView<T, 2>& a, const ArrayView<index_t, 1>& pivots,
               const ArrayView<T, 2>& inverse) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_DENSE_FACTOR_H_
