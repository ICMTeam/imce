// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Direct solves of dense systems with an automatic choice of the
 *   factorisation: structure analysis, a cost model, and reusable
 *   factorisations, for `double` in host memory.
 *
 * **Structure.** AnalyzeStructure() reads an @f$m \times n@f$ matrix and
 * reports its lower and upper bandwidths @f$k_l@f$ and @f$k_u@f$ (the
 * largest @f$i - j@f$ and @f$j - i@f$ of an element @f$a_{ij} \ne 0@f$, 0
 * when there is none), whether it is symmetric (square and
 * @f$a_{ij} = a_{ji}@f$ exactly for every pair) and whether every diagonal
 * element is positive. The structure is read from the values: an element
 * equal to zero (also @f$-0@f$) counts as absent.
 *
 * **Methods and admissibility.** DirectMethod lists the factorisations.
 * For a square matrix of order @f$n@f$: DirectMethod::kDiagonal is
 * admissible when @f$k_l = k_u = 0@f$; kLowerTriangular when @f$k_u = 0@f$;
 * kUpperTriangular when @f$k_l = 0@f$; kBanded, kLu and kQr always;
 * kCholesky when the matrix is symmetric with a positive diagonal; kLdlt
 * when it is symmetric. For a matrix that is not square only kQr is
 * admissible (least squares for @f$m > n@f$, the solution of least norm
 * for @f$m < n@f$).
 *
 * **Cost model.** DirectMethodCost() states the cost of factoring and of
 * one solve with one right-hand side, in floating-point operations
 * (leading terms; a model, not a measurement):
 * - kDiagonal @f$n@f$;
 * - kLowerTriangular @f$n (2 k_l + 1)@f$, kUpperTriangular
 *   @f$n (2 k_u + 1)@f$ (substitution over the band only);
 * - kBanded @f$n (2 k_l (k_l + k_u + 1) + 4 k_l + 2 k_u + 1)@f$ (band LU
 *   with partial pivoting, whose upper factor has @f$k_l + k_u@f$
 *   diagonals);
 * - kCholesky and kLdlt @f$n^3/3 + 2 n^2@f$;
 * - kLu @f$2 n^3/3 + 2 n^2@f$;
 * - kQr @f$2 p q^2 - 2 q^3/3 + 4 p q@f$ with @f$p = \max(m, n)@f$ and
 *   @f$q = \min(m, n)@f$.
 *
 * ChooseDirectMethod() returns the admissible method of least cost; of
 * methods of equal cost the first in the order of DirectMethod. The
 * factorisation is then made by FactorDirect(); when the chosen method is
 * kCholesky and the Cholesky factorisation reports the matrix not positive
 * definite, FactorDirect() factors it with kLdlt instead, and
 * DirectFactorization::method() tells the method used.
 *
 * **Factorisations.** kCholesky, kLdlt, kLu and kQr call CholeskyFactor(),
 * LdltFactor(), LuFactor() and QrFactor() of foundation.linalg
 * (dense_factor.h) on a copy, and their solves CholeskySolve(),
 * LdltSolve(), LuSolve(), and QrApplyQ() followed by a triangular
 * substitution (or, for @f$m < n@f$, the factorisation of @f$A^T@f$ and the
 * solution of least norm); their singular reports are those of
 * dense_factor.h. kDiagonal, kLowerTriangular and kUpperTriangular keep a
 * copy of the matrix and solve by division and substitution; kBanded keeps
 * the band LU factors with partial pivoting (the first element of largest
 * magnitude in the column), written from the mathematics. For these four,
 * with @f$u@f$ the unit roundoff (`epsilon / 2`) and @f$s@f$ the largest
 * magnitude of an element, a diagonal element or pivot @f$|d| \le
 * n\,u\,s@f$ (every element of a non-empty matrix when @f$s = 0@f$) is
 * reported singular with ErrorCode::kNumerical, the threshold
 * dense_factor.h applies.
 *
 * **Backward error.** For a square matrix every solve checks its result:
 * with @f$r = b - A x@f$ evaluated in `double` from a copy of A, the
 * normwise backward error @f$\eta = \|r\|_\infty / (\|A\|_\infty
 * \|x\|_\infty + \|b\|_\infty)@f$ (0 when @f$r = 0@f$) must be at most
 * @f$8 (n + 1) u@f$. While it is not, the solve refines the solution, at
 * most 3 times, by @f$x \leftarrow x + d@f$ with @f$A d = r@f$ solved by the
 * same factors (iterative refinement in fixed precision, Higham, chapter
 * 12); a column whose backward error still exceeds the bound is reported
 * with ErrorCode::kNumerical, so a factorisation whose growth leaves no
 * accurate solution (LU or band LU with partial pivoting on a matrix of
 * exponential growth) does not return one as a success. Least squares and
 * least norm (kQr on a matrix that is not square) are not checked: the
 * residual of an inconsistent least-squares problem is not zero, and this
 * measure does not apply to it. Every solve reports a solution with an
 * element that is not finite with ErrorCode::kNumerical.
 *
 * **Reuse.** A DirectFactorization owns its factors (it copies the matrix,
 * so later changes to the matrix do not reach it) and solves any number of
 * right-hand sides, any number of columns at a time, without factoring
 * again. Solve() does not change the factorisation.
 *
 * **Refusals.** A matrix with an element that is not finite is refused
 * with ErrorCode::kInvalidArgument, a matrix or vector not in host memory
 * with ErrorCode::kMemoryAccess; a refused call writes nothing. Allocation
 * failures of the internal storage (std::vector) terminate.
 *
 * **Accuracy.** The solutions are backward stable as the factorisations
 * are (dense_factor.h; for the band LU and the substitutions Higham,
 * Accuracy and Stability of Numerical Algorithms, 2nd ed., chapters 8 and
 * 9); nothing is claimed where an intermediate quantity overflows or
 * underflows (docs/OS.md, "Numeric domain").
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_DIRECT_SOLVE_H_
#define IMCE_KERNELS_ALGEBRA_DIRECT_SOLVE_H_

#include <cstdint>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

namespace imce {

namespace internal_direct {
class DenseAccess;
class SparseAccess;
}  // namespace internal_direct

/**
 * @brief The direct methods, in the order that breaks ties of cost.
 * @ingroup imce_kernels
 */
enum class DirectMethod : std::uint8_t {
  kDiagonal,         ///< Division by the diagonal.
  kLowerTriangular,  ///< Forward substitution.
  kUpperTriangular,  ///< Back substitution.
  kBanded,           ///< Band LU with partial pivoting.
  kCholesky,         ///< @f$A = L L^T@f$ (dense_factor.h).
  kLdlt,             ///< @f$P A P^T = L D L^T@f$, Bunch–Kaufman.
  kLu,               ///< @f$P A = L U@f$, partial pivoting.
  kQr,               ///< @f$A = Q R@f$ (or @f$A^T = Q R@f$ for m < n).
  kSparseCholesky,   ///< Sparse Cholesky (sparse_direct.h).
  kSparseLu,         ///< Sparse LU (sparse_direct.h).
};

/**
 * @brief The structure of a dense matrix (see the file).
 * @ingroup imce_kernels
 */
struct MatrixStructure {
  index_t rows = 0;                ///< @f$m@f$.
  index_t cols = 0;                ///< @f$n@f$.
  index_t lower_bandwidth = 0;     ///< @f$k_l@f$.
  index_t upper_bandwidth = 0;     ///< @f$k_u@f$.
  bool symmetric = false;          ///< Square with @f$a_{ij} = a_{ji}@f$.
  bool positive_diagonal = false;  ///< Square, every @f$a_{ii} > 0@f$.
};

/**
 * @brief Which method FactorDirect() uses.
 * @ingroup imce_kernels
 */
enum class DirectChoice : std::uint8_t {
  kAutomatic,        ///< ChooseDirectMethod() of the structure.
  kDiagonal,         ///< DirectMethod::kDiagonal.
  kLowerTriangular,  ///< DirectMethod::kLowerTriangular.
  kUpperTriangular,  ///< DirectMethod::kUpperTriangular.
  kBanded,           ///< DirectMethod::kBanded.
  kCholesky,         ///< DirectMethod::kCholesky (no fallback to kLdlt).
  kLdlt,             ///< DirectMethod::kLdlt.
  kLu,               ///< DirectMethod::kLu.
  kQr,               ///< DirectMethod::kQr.
};

/**
 * @brief The structure of `a`.
 * @param[in] a An @f$m \times n@f$ matrix of any strides, in host memory.
 * @return The structure; ErrorCode::kMemoryAccess for a matrix not in host
 *   memory; ErrorCode::kInvalidArgument for an element that is not finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<MatrixStructure> AnalyzeStructure(
    const ReadOnlyArrayView<double, 2>& a) noexcept;

/**
 * @brief Whether `method` is admissible for `structure` (see the file).
 * @param[in] method A dense method (kSparseCholesky and kSparseLu are
 *   never admissible here).
 * @param[in] structure The structure.
 * @return Whether the method may factor a matrix of this structure.
 * @ingroup imce_kernels
 */
[[nodiscard]] bool DirectMethodAdmissible(
    DirectMethod method, const MatrixStructure& structure) noexcept;

/**
 * @brief The cost model of the file for `method` and `structure`.
 * @param[in] method A dense method.
 * @param[in] structure The structure.
 * @return The cost in floating-point operations, evaluated in `double`;
 *   0 for kSparseCholesky and kSparseLu, whose cost depends on the fill.
 * @ingroup imce_kernels
 */
[[nodiscard]] double DirectMethodCost(
    DirectMethod method, const MatrixStructure& structure) noexcept;

/**
 * @brief The admissible method of least cost (ties: the first in the order
 *   of DirectMethod).
 * @param[in] structure The structure.
 * @return The method; DirectMethod::kQr for a matrix that is not square,
 *   DirectMethod::kDiagonal for a 0 x 0 matrix.
 * @ingroup imce_kernels
 */
[[nodiscard]] DirectMethod ChooseDirectMethod(
    const MatrixStructure& structure) noexcept;

/**
 * @brief The factors of one matrix, reusable for any number of solves.
 *   Move-only; made by FactorDirect().
 * @ingroup imce_kernels
 */
class DirectFactorization {
 public:
  /**
   * @brief An empty factorisation of a 0 x 0 matrix (kDiagonal).
   * @ingroup imce_kernels
   */
  DirectFactorization() noexcept = default;
  DirectFactorization(const DirectFactorization&) = delete;
  DirectFactorization& operator=(const DirectFactorization&) = delete;
  /**
   * @brief Takes the factors of `other`, which becomes empty.
   * @param[in,out] other The factorisation moved from.
   * @ingroup imce_kernels
   */
  DirectFactorization(DirectFactorization&& other) noexcept;
  /**
   * @brief Takes the factors of `other`, which becomes empty.
   * @param[in,out] other The factorisation moved from.
   * @return This factorisation.
   * @ingroup imce_kernels
   */
  DirectFactorization& operator=(DirectFactorization&& other) noexcept;
  ~DirectFactorization() = default;

  /**
   * @brief The method of the factors (after a fallback, kLdlt).
   * @return The method.
   * @ingroup imce_kernels
   */
  [[nodiscard]] DirectMethod method() const noexcept { return method_; }
  /**
   * @brief The structure the analysis found.
   * @return The structure.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const MatrixStructure& structure() const noexcept {
    return structure_;
  }

  /**
   * @brief Solves @f$A X = B@f$ (least squares, or least norm, for kQr on a
   *   matrix that is not square) for every column of B.
   * @param[in] b @f$B@f$, @f$m \times r@f$, any strides, host memory.
   * @param[out] x @f$X@f$, @f$n \times r@f$, any strides, host memory.
   * @return OK; ErrorCode::kShape for extents that do not agree;
   *   ErrorCode::kMemoryAccess for an operand not in host memory;
   *   ErrorCode::kInvalidArgument for `x` sharing memory with `b`;
   *   ErrorCode::kNumerical for a solution with an element that is not
   *   finite or, for a square matrix, a backward error above the bound of
   *   the file after refinement (`x` then holds the computed values). A
   *   refusal leaves `x` unchanged; the factorisation is never changed.
   *   With no column (@f$r = 0@f$) nothing is computed.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const ReadOnlyArrayView<double, 2>& b,
                             const ArrayView<double, 2>& x) const noexcept;

 private:
  friend class internal_direct::DenseAccess;

  [[nodiscard]] Status FactorWith(const ReadOnlyArrayView<double, 2>& a,
                                  DirectMethod method) noexcept;
  [[nodiscard]] Status FactorBanded(const ReadOnlyArrayView<double, 2>& a,
                                    double threshold) noexcept;
  [[nodiscard]] Status FactorQr(const ReadOnlyArrayView<double, 2>& a,
                                double largest) noexcept;
  [[nodiscard]] Status SolveColumn(std::vector<double>& work) const noexcept;
  void SolveSubstitution(std::vector<double>& work) const noexcept;
  void SolveBandedColumn(std::vector<double>& work) const noexcept;
  [[nodiscard]] Status SolveQrColumn(std::vector<double>& work) const noexcept;
  void KeepMatrix(const ReadOnlyArrayView<double, 2>& a, bool band) noexcept;
  void Product(const std::vector<double>& x,
               std::vector<double>& ax) const noexcept;

  DirectMethod method_ = DirectMethod::kDiagonal;
  MatrixStructure structure_;
  index_t ld_ = 0;               // leading dimension of factors_
  std::vector<double> factors_;  // the factors, column-major
  std::vector<index_t> pivots_;  // pivots (LU, LDLT, band LU)
  std::vector<double> tau_;      // Householder scalars (QR)
  std::vector<double> matrix_;   // A for the residual: band or n x n
  double norm_ = 0.0;            // ||A||_inf
};

/**
 * @brief Analyses `a`, chooses the method (or takes `choice`) and factors
 *   a copy of `a`.
 * @param[in] a An @f$m \times n@f$ matrix of any strides, in host memory;
 *   read only.
 * @param[in] choice DirectChoice::kAutomatic or a method.
 * @return The factorisation; the refusals of AnalyzeStructure();
 *   ErrorCode::kInvalidArgument for a choice outside the enumerators or a
 *   method not admissible for the structure; ErrorCode::kNumerical for a
 *   matrix reported singular (or, for an explicit kCholesky, not positive
 *   definite) by the method used.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<DirectFactorization> FactorDirect(
    const ReadOnlyArrayView<double, 2>& a,
    DirectChoice choice = DirectChoice::kAutomatic) noexcept;

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_DIRECT_SOLVE_H_
