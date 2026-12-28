// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Direct solves of sparse systems: a fill-reducing ordering, sparse
 *   Cholesky and sparse LU factorisations, and an automatic choice among
 *   them and the diagonal and triangular solves, for square CSR matrices
 *   of `double` in host memory.
 *
 * Written from the mathematics (George and Liu, Computer Solution of Large
 * Sparse Positive Definite Systems, 1981; Davis, Direct Methods for Sparse
 * Linear Systems, 2006, chapters 4 to 7, for the definitions only).
 *
 * **Pattern.** The pattern of a matrix is the set of its stored entries
 * whose value is not zero (an explicit zero, also @f$-0@f$, counts as
 * absent). The graph of the matrix has a vertex per row and an edge
 * @f$\{i, j\}@f$, @f$i \ne j@f$, when @f$(i, j)@f$ or @f$(j, i)@f$ is in
 * the pattern of A: the structural union of the patterns of A and
 * @f$A^T@f$, in which an edge is kept even where @f$a_{ij} + a_{ji} = 0@f$.
 *
 * **Orderings.** FillReducingOrdering() returns a permutation `perm`
 * (`perm[k]` is the row and column of A that becomes row and column `k` of
 * @f$B = P A P^T@f$, @f$b_{ij} = a_{\mathrm{perm}[i]\,\mathrm{perm}[j]}@f$).
 * FillOrdering::kNatural is the identity. FillOrdering::kMinimumDegree
 * eliminates the vertices of the graph one at a time, each time a vertex
 * of least degree in the current elimination graph (the vertex of
 * smallest index among those of least degree); eliminating a vertex joins
 * its remaining neighbours pairwise and removes it. Its time is
 * @f$O(n^2)@f$ for the choices plus the work of forming the elimination
 * graphs, which merges neighbour lists and can be quadratic in @f$n@f$
 * even where the factorisation is linear (the leaves of a star each rescan
 * the list of the centre); it is meant for the systems of the kernels, not
 * for millions of unknowns.
 *
 * **Factorisations.** FactorSparse() factors @f$B = P A P^T@f$ with the
 * ordering of its options:
 * - DirectMethod::kSparseCholesky: @f$B = L L^T@f$ for a symmetric matrix
 *   (@f$a_{ij} = a_{ji}@f$ exactly, an absent entry counting as zero). The
 *   pattern of L is the pattern of the elimination graphs (the symbolic
 *   factorisation: column @f$k@f$ of L holds row @f$k@f$ and the neighbours
 *   of vertex @f$k@f$ when it is eliminated), and the values are computed
 *   column by column from the earlier columns (left-looking). A pivot
 *   @f$d_k = b_{kk} - \sum_{j<k} l_{kj}^2 \le n\,u\,s@f$ (@f$u@f$ the unit
 *   roundoff, @f$s@f$ the largest magnitude of an entry) is reported with
 *   ErrorCode::kNumerical: the matrix is not positive definite (the
 *   threshold of dense_factor.h).
 * - DirectMethod::kSparseLu: @f$\Pi B = L U@f$ with threshold partial
 *   pivoting by rows, column by column from the earlier columns
 *   (left-looking). For column @f$k@f$, among the rows not yet pivotal with
 *   the largest magnitude @f$\mu@f$ of the updated column, the diagonal row
 *   @f$k@f$ of B is the pivot when its magnitude exceeds @f$n\,u\,s@f$ and
 *   is at least @f$t\,\mu@f$ (@f$t@f$ = `pivot_threshold`), otherwise the
 *   row of largest magnitude (of equal magnitudes the smallest row of B);
 *   so every multiplier is at most @f$1/t@f$ in magnitude. A pivot of
 *   magnitude at most @f$n\,u\,s@f$ is reported with ErrorCode::kNumerical
 *   (singular). An entry of L or U whose value is exactly zero is not
 *   stored. The ordering is applied to rows and columns alike, which keeps
 *   the fill of the symmetric pattern where the diagonal pivots are taken.
 *
 * **Choice.** With SparseChoice::kAutomatic a matrix whose pattern has no
 * entry off the diagonal is solved by division (DirectMethod::kDiagonal),
 * one with none above it by forward substitution
 * (DirectMethod::kLowerTriangular), one with none below it by back
 * substitution (DirectMethod::kUpperTriangular), all without ordering and
 * with a diagonal of magnitude at most @f$n\,u\,s@f$ reported singular; a
 * symmetric matrix with a positive diagonal by sparse Cholesky, which,
 * when it reports the matrix not positive definite, is replaced by sparse
 * LU; any other matrix by sparse LU.
 *
 * **Backward error.** Every solve checks its result as direct_solve.h
 * states it: with @f$r = b - A x@f$ evaluated in `double` from a copy of
 * the pattern of A, @f$\eta = \|r\|_\infty / (\|A\|_\infty
 * \|x\|_\infty + \|b\|_\infty)@f$ (0 when @f$r = 0@f$) must be at most
 * @f$8 (n + 1) u@f$, after at most 3 steps of iterative refinement with the
 * same factors; otherwise the solve reports ErrorCode::kNumerical.
 *
 * **Reuse.** A SparseFactorization owns its factors and its permutation
 * and solves any number of right-hand sides without factoring again.
 * factor_entries() counts the stored entries of its factors: for sparse
 * Cholesky those of L, the diagonal included; for sparse LU those of L
 * below its unit diagonal (which is not stored) and those of U, its
 * diagonal included; for the diagonal and triangular solves the entries
 * of the pattern.
 *
 * **Refusals.** A matrix not in host memory is refused with
 * ErrorCode::kMemoryAccess, one that is not square with ErrorCode::kShape,
 * one with a value that is not finite, options outside their enumerators
 * or a pivot threshold outside @f$[2^{-500}, 1]@f$ (the numeric domain of
 * docs/OS.md for a scalar parameter) with ErrorCode::kInvalidArgument.
 * Allocation failures of the internal storage (std::vector) terminate.
 *
 * **Accuracy.** Backward stable as Cholesky and LU with threshold
 * pivoting are (Higham, Accuracy and Stability of Numerical Algorithms,
 * 2nd ed., chapters 9 and 10; the growth of LU depends on @f$1/t@f$);
 * nothing is claimed where an intermediate quantity overflows or
 * underflows (docs/OS.md, "Numeric domain").
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_SPARSE_DIRECT_H_
#define IMCE_KERNELS_ALGEBRA_SPARSE_DIRECT_H_

#include <cstdint>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/direct_solve.h"

namespace imce {

/**
 * @brief The orderings of FillReducingOrdering().
 * @ingroup imce_kernels
 */
enum class FillOrdering : std::uint8_t {
  kNatural,        ///< The identity.
  kMinimumDegree,  ///< Minimum degree on the graph of @f$A + A^T@f$.
};

/**
 * @brief Which method FactorSparse() uses.
 * @ingroup imce_kernels
 */
enum class SparseChoice : std::uint8_t {
  kAutomatic,  ///< The choice of the file.
  kCholesky,   ///< Sparse Cholesky (no fallback to sparse LU).
  kLu,         ///< Sparse LU.
};

/**
 * @brief The options of FactorSparse().
 * @ingroup imce_kernels
 */
struct SparseDirectOptions {
  /// The ordering of the factorisations (not of the diagonal and
  /// triangular solves).
  FillOrdering ordering = FillOrdering::kMinimumDegree;
  /// The method.
  SparseChoice choice = SparseChoice::kAutomatic;
  /// @f$t \in [2^{-500}, 1]@f$ of the LU pivoting; 1 is partial
  /// pivoting.
  double pivot_threshold = 0.1;
};

/**
 * @brief The ordering `ordering` of the graph of `a` (see the file).
 * @param[in] a A square CSR matrix in host memory.
 * @param[in] ordering The ordering.
 * @return `perm`, a permutation of @f$0, \ldots, n-1@f$;
 *   ErrorCode::kMemoryAccess for a matrix not in host memory;
 *   ErrorCode::kShape for one that is not square;
 *   ErrorCode::kInvalidArgument for an ordering outside the enumerators.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<std::vector<index_t>> FillReducingOrdering(
    const CsrMatrix<double>& a, FillOrdering ordering) noexcept;

/**
 * @brief The factors of one sparse matrix, reusable for any number of
 *   solves. Move-only; made by FactorSparse().
 * @ingroup imce_kernels
 */
class SparseFactorization {
 public:
  /**
   * @brief An empty factorisation of a 0 x 0 matrix (kDiagonal).
   * @ingroup imce_kernels
   */
  SparseFactorization() noexcept = default;
  SparseFactorization(const SparseFactorization&) = delete;
  SparseFactorization& operator=(const SparseFactorization&) = delete;
  /**
   * @brief Takes the factors of `other`, which becomes empty.
   * @param[in,out] other The factorisation moved from.
   * @ingroup imce_kernels
   */
  SparseFactorization(SparseFactorization&& other) noexcept;
  /**
   * @brief Takes the factors of `other`, which becomes empty.
   * @param[in,out] other The factorisation moved from.
   * @return This factorisation.
   * @ingroup imce_kernels
   */
  SparseFactorization& operator=(SparseFactorization&& other) noexcept;
  ~SparseFactorization() = default;

  /**
   * @brief The method: kDiagonal, kLowerTriangular, kUpperTriangular,
   *   kSparseCholesky or kSparseLu.
   * @return The method.
   * @ingroup imce_kernels
   */
  [[nodiscard]] DirectMethod method() const noexcept { return method_; }
  /**
   * @brief The order @f$n@f$ of the matrix.
   * @return @f$n@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t rows() const noexcept { return n_; }
  /**
   * @brief The permutation of the factorisation (the identity for the
   *   diagonal and triangular solves).
   * @return `perm` as FillReducingOrdering() states it.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const std::vector<index_t>& permutation() const noexcept {
    return perm_;
  }
  /**
   * @brief For kSparseLu, the row of @f$B@f$ that is pivotal at each step
   *   (step @f$k@f$ factors column @f$k@f$ of @f$B@f$); empty for the
   *   other methods.
   * @return The pivotal rows.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const std::vector<index_t>& pivot_rows() const noexcept {
    return pivot_rows_;
  }
  /**
   * @brief The stored entries of the factors (see the file).
   * @return The count.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t factor_entries() const noexcept;

  /**
   * @brief Solves @f$A x = b@f$.
   * @param[in] b @f$b@f$, @f$n@f$ elements of any stride, host memory.
   * @param[out] x @f$x@f$, @f$n@f$ elements of any stride, host memory.
   * @return OK; ErrorCode::kShape for vectors of another size;
   *   ErrorCode::kMemoryAccess for a vector not in host memory;
   *   ErrorCode::kInvalidArgument for `x` sharing memory with `b`;
   *   ErrorCode::kNumerical for a solution with an element that is not
   *   finite or a backward error above the bound of the file after
   *   refinement (`x` then holds the computed values). A refusal leaves `x`
   *   unchanged; the factorisation is never changed.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const ReadOnlyArrayView<double, 1>& b,
                             const ArrayView<double, 1>& x) const noexcept;

 private:
  friend class internal_direct::SparseAccess;

  [[nodiscard]] Status FactorTriangle(const CsrMatrix<double>& a,
                                      DirectMethod method,
                                      double threshold) noexcept;
  [[nodiscard]] Status FactorCholesky(const CsrMatrix<double>& a,
                                      double threshold) noexcept;
  [[nodiscard]] Status FactorLu(const CsrMatrix<double>& a, double threshold,
                                double pivot_threshold) noexcept;
  void SolveTriangle(std::vector<double>& x) const noexcept;
  void SolveCholesky(std::vector<double>& c) const noexcept;
  void SolveLu(std::vector<double>& c) const noexcept;
  void KeepMatrix(const CsrMatrix<double>& a) noexcept;
  void SolveOnce(std::vector<double>& work) const noexcept;
  void Product(const std::vector<double>& x,
               std::vector<double>& ax) const noexcept;

  DirectMethod method_ = DirectMethod::kDiagonal;
  index_t n_ = 0;
  std::vector<index_t> perm_;
  // Columns of L (Cholesky: diagonal first; LU: strictly lower, rows of B
  // before pivoting), or the rows of the triangle (diagonal and
  // triangular solves, diagonal last for kLowerTriangular and first
  // otherwise).
  std::vector<index_t> l_offsets_;
  std::vector<index_t> l_indices_;
  std::vector<double> l_values_;
  // Columns of U (LU: steps, diagonal last).
  std::vector<index_t> u_offsets_;
  std::vector<index_t> u_indices_;
  std::vector<double> u_values_;
  std::vector<index_t> pivot_rows_;  // LU: the row of B pivotal at step k
  // A for the residual: its pattern by rows, and ||A||_inf.
  std::vector<index_t> a_offsets_;
  std::vector<index_t> a_indices_;
  std::vector<double> a_values_;
  double norm_ = 0.0;
};

/**
 * @brief Factors a square sparse matrix with the method and ordering of
 *   `options` (see the file).
 * @param[in] a A square CSR matrix in host memory; read only.
 * @param[in] options The options.
 * @return The factorisation; the refusals of the file;
 *   ErrorCode::kInvalidArgument also for SparseChoice::kCholesky on a
 *   matrix that is not symmetric; ErrorCode::kNumerical for a matrix
 *   reported singular, or not positive definite by an explicit
 *   SparseChoice::kCholesky.
 * @ingroup imce_kernels
 */
[[nodiscard]] Result<SparseFactorization> FactorSparse(
    const CsrMatrix<double>& a,
    const SparseDirectOptions& options = SparseDirectOptions()) noexcept;

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_SPARSE_DIRECT_H_
