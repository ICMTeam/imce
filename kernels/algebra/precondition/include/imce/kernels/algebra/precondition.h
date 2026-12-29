// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief General-purpose preconditioners of kernels.algebra: the common
 *   base, the report, and the Jacobi, block Jacobi and SSOR preconditioners
 *   of a sparse matrix.
 *
 * A preconditioner of a square matrix @f$A@f$ of order @f$n@f$ is a
 * LinearOperator (linear_operator.h) that applies a matrix
 * @f$M \approx A^{-1}@f$, so that it can be passed as KrylovOptions::left
 * or KrylovOptions::right to SolveKrylov() (krylov.h). The preconditioners
 * of this module are
 *
 * - MakeJacobi() (this file): @f$M = D^{-1}@f$, defined when no diagonal
 *   entry is zero;
 * - MakeBlockJacobi() (this file): @f$M = \mathrm{blockdiag}(A_{kk})^{-1}@f$,
 *   defined when every diagonal block is nonsingular;
 * - MakeSsor() (this file): @f$M = \omega(2-\omega)(D+\omega U)^{-1} D
 *   (D+\omega L)^{-1}@f$, defined when no diagonal entry is zero, for
 *   @f$0 < \omega < 2@f$;
 * - MakeIlu0() and MakeIlut() (incomplete_factorization.h): @f$M = U^{-1}
 *   L^{-1}@f$ of ILU(0) and ILUT(@f$\tau, p@f$), defined when no pivot is
 *   zero;
 * - MakeIc0() (incomplete_factorization.h): @f$M = L^{-T} L^{-1}@f$ of
 *   IC(0), defined when every pivot is positive;
 * - MakeChebyshev() (chebyshev.h): @f$M = p(A)@f$, a polynomial for the
 *   interval @f$0 < \lambda_{\min} < \lambda_{\max}@f$;
 * - MakeSparseApproximateInverse() (approximate_inverse.h): the @f$M@f$ on
 *   the pattern of @f$A@f$ that minimises @f$\|A M - I\|_F@f$, defined
 *   when every column's least-squares problem has full rank;
 *
 * with @f$A = D + L + U@f$, @f$D@f$ the diagonal and @f$L@f$, @f$U@f$ the
 * strict lower and upper parts. Every preconditioner but Chebyshev is made
 * from a CsrMatrix (foundation.sparse), of which it keeps its own copies or
 * factors (later changes to the matrix do not reach it); Chebyshev applies
 * a LinearOperator it does not own.
 *
 * **Memory and scalars.** `T` is `float` or `double`; the matrix and every
 * vector are in host memory: a matrix or operator in another space is
 * refused with ErrorCode::kMemoryAccess, and Apply() refuses vectors in
 * another space as every LinearOperator does.
 *
 * **Application.** Apply() with Transpose::kNo computes
 * @f$y \leftarrow \alpha M x + \beta y@f$ with the conventions of
 * linear_operator.h: @f$M x@f$ is formed in a temporary by the
 * preconditioner's own solve, then @f$y_i \leftarrow \alpha (Mx)_i +
 * \beta y_i@f$ (@f$y@f$ not read when @f$\beta = 0@f$). @f$M^T@f$ is not
 * provided: Apply() with Transpose::kTranspose or
 * Transpose::kConjugateTranspose returns ErrorCode::kInvalidArgument without
 * writing @f$y@f$ whenever it would apply @f$M@f$ (that is, unless
 * @f$\alpha = 0@f$ or @f$y@f$ is empty, which the base class handles
 * without the operator). Diagonal() writes @f$M_{ii}@f$; except for Jacobi
 * it probes @f$M@f$ with the unit vectors (@f$n@f$ solves). The solves are
 * deterministic: they take the entries in the stored order (columns
 * increasing within a row) and the same input gives the same bits.
 *
 * An empty matrix (order 0, including a default-constructed or moved-from
 * CsrMatrix) gives an empty preconditioner with 0 entries.
 *
 * **Failures.** A factory first checks its arguments and refuses, writing
 * nothing (the report included): ErrorCode::kMemoryAccess for a matrix
 * outside host memory, ErrorCode::kShape for a matrix that is not square,
 * ErrorCode::kInvalidArgument for an option outside its range or the
 * numeric domain. After the checks it writes the report, if one is given:
 * on success PreconditionerFailure::kNone, row @f$-1@f$ and the stored
 * entries; when @f$M@f$ is not defined for the matrix it returns
 * ErrorCode::kNumerical and the report names the failure and the first row
 * (in the order of the construction) where it occurs, with entries 0. It
 * returns ErrorCode::kAllocation when memory runs out and
 * ErrorCode::kOverflow when a size it must form does not fit `index_t`.
 *
 * **Numeric domain.** Scalar options must be in the numeric domain of the
 * operator interface (InOperatorDomain()). The matrix entries are a
 * precondition, not scanned: for entries outside the domain, or where an
 * intermediate overflows or underflows, the result is unspecified but
 * memory-safe (docs/OS.md, Numeric domain). The zero tests are exact
 * comparisons with zero; a tiny pivot is not refused.
 *
 * **Lifetimes.** A preconditioner owns its storage (Chebyshev holds a
 * pointer to its operator, which must outlive it). Apply() and Diagonal()
 * are const and allocate their temporaries per call.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_PRECONDITION_H_
#define IMCE_KERNELS_ALGEBRA_PRECONDITION_H_

#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce {

/**
 * @brief Why a preconditioner is not defined for a matrix.
 * @ingroup imce_kernels
 */
enum class PreconditionerFailure : std::uint8_t {
  /// The preconditioner was made.
  kNone = 0,
  /// Jacobi and SSOR: a diagonal entry is zero or not stored.
  kZeroDiagonal = 1,
  /// Block Jacobi, ILU(0) and ILUT: a pivot is exactly zero (or, for ILU(0)
  /// and ILUT, a diagonal entry of @f$U@f$ is not stored).
  kZeroPivot = 2,
  /// IC(0): a pivot @f$a_{ii} - \sum_k l_{ik}^2@f$ is not positive (or the
  /// diagonal entry is not stored).
  kNonPositivePivot = 3,
  /// Sparse approximate inverse: a least-squares problem of a column is
  /// rank-deficient (a Householder column norm is exactly zero).
  kRankDeficient = 4,
};

/**
 * @brief What a factory did, written only after its checks.
 * @ingroup imce_kernels
 */
struct PreconditionerReport {
  /// PreconditionerFailure::kNone, or why @f$M@f$ is not defined.
  PreconditionerFailure failure = PreconditionerFailure::kNone;
  /// The first row (for the approximate inverse, column) of a failure, or
  /// @f$-1@f$.
  index_t row = -1;
  /// The entries the preconditioner stores: @f$n@f$ (Jacobi), the summed
  /// squares of the block orders (block Jacobi), the stored entries of the
  /// matrix (SSOR, ILU(0), sparse approximate inverse), of @f$L@f$ and
  /// @f$U@f$ with the diagonal of @f$U@f$ (ILUT), of @f$L@f$ with its
  /// diagonal (IC(0)); 0 on a failure.
  index_t entries = 0;
};

/// The largest block order of MakeBlockJacobi().
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxBlockJacobiSize = 4096;

namespace internal_precondition {

/**
 * @brief A host array of `n` zeros.
 * @tparam U The element type.
 * @param[in] n The extent, at least 0.
 * @return The array, or the failure of CreateArray().
 * @ingroup imce_kernels
 */
template <class U>
[[nodiscard]] Result<Array<U, 1>> HostArray(index_t n) noexcept {
  Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<U, 1>(MemorySpace::kHost, *extents);
}

/**
 * @brief The arrays of a host CSR matrix as pointers.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct HostCsr {
  /// The order.
  index_t n = 0;
  /// The @f$n + 1@f$ row offsets.
  const index_t* offsets = nullptr;
  /// The column of each entry.
  const index_t* columns = nullptr;
  /// The value of each entry.
  const T* values = nullptr;
};

/// The one offset of an empty matrix that stores no array.
/// @ingroup imce_kernels
inline constexpr index_t kNoEntries[1] = {0};

/**
 * @brief The pointers of a host CSR matrix. A default-constructed or
 *   moved-from matrix (0 by 0, its offsets without an element) is given
 *   the single offset 0.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix, in host memory.
 * @return Its arrays.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] HostCsr<T> Raw(const CsrMatrix<T>& a) noexcept {
  if (a.row_offsets().extent(0) == 0) {
    return HostCsr<T>{0, kNoEntries, nullptr, nullptr};
  }
  return HostCsr<T>{a.rows(), a.row_offsets().data(), a.col_indices().data(),
                    a.values().data()};
}

/**
 * @brief Refuses a matrix outside host memory or not square.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix.
 * @return OK, ErrorCode::kMemoryAccess or ErrorCode::kShape.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckMatrix(const CsrMatrix<T>& a) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "a preconditioner's matrix must be in host memory");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape,
                  "a preconditioner's matrix must be square");
  }
  return Status::Ok();
}

/**
 * @brief The position of the stored diagonal entry of row `i`, or
 *   @f$-1@f$.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix.
 * @param[in] i The row.
 * @return The position in `a.columns` and `a.values`, or @f$-1@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t FindDiagonal(const HostCsr<T>& a, index_t i) noexcept {
  for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
    if (a.columns[k] == i) {
      return k;
    }
  }
  return -1;
}

/**
 * @brief Writes the report of a success.
 * @param[out] report The report, or null.
 * @param[in] entries The stored entries.
 * @ingroup imce_kernels
 */
inline void Succeeded(PreconditionerReport* report, index_t entries) noexcept {
  if (report != nullptr) {
    *report = PreconditionerReport{PreconditionerFailure::kNone, -1, entries};
  }
}

/**
 * @brief Writes the report of a failure and returns its status.
 * @param[out] report The report, or null.
 * @param[in] failure Why @f$M@f$ is not defined.
 * @param[in] row The first row of the failure.
 * @param[in] message The message of the status.
 * @return ErrorCode::kNumerical with `message`.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Failed(PreconditionerReport* report,
                                   PreconditionerFailure failure, index_t row,
                                   const char* message) noexcept {
  if (report != nullptr) {
    *report = PreconditionerReport{failure, row, 0};
  }
  return Status(ErrorCode::kNumerical, message);
}

/**
 * @brief @f$a b@f$, or ErrorCode::kOverflow when it does not fit
 *   `index_t`.
 * @param[in] a A factor, at least 0.
 * @param[in] b A factor, at least 0.
 * @return The product, or ErrorCode::kOverflow.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<index_t> Product(index_t a, index_t b) noexcept {
  index_t product = 0;
  if (__builtin_mul_overflow(a, b, &product)) {
    return Status(ErrorCode::kOverflow, "a preconditioner's size overflows");
  }
  return product;
}

/**
 * @brief @f$a + b@f$, or ErrorCode::kOverflow when it does not fit
 *   `index_t`.
 * @param[in] a A term, at least 0.
 * @param[in] b A term, at least 0.
 * @return The sum, or ErrorCode::kOverflow.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<index_t> Sum(index_t a, index_t b) noexcept {
  index_t sum = 0;
  if (__builtin_add_overflow(a, b, &sum)) {
    return Status(ErrorCode::kOverflow, "a preconditioner's size overflows");
  }
  return sum;
}

}  // namespace internal_precondition

/**
 * @brief The base of the preconditioners: a square LinearOperator in host
 *   memory that applies @f$M@f$ through the derived class's Solve() (see
 *   the file for the conventions).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Preconditioner : public LinearOperator<T> {
 public:
  /**
   * @brief Destroys the preconditioner and its storage.
   * @ingroup imce_kernels
   */
  ~Preconditioner() override = default;
  /**
   * @brief Not copyable.
   * @ingroup imce_kernels
   */
  Preconditioner(const Preconditioner&) = delete;
  /**
   * @brief Not copyable.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  Preconditioner& operator=(const Preconditioner&) = delete;

 protected:
  /**
   * @brief Sets the order.
   * @param[in] n The order @f$n \ge 0@f$.
   * @ingroup imce_kernels
   */
  explicit Preconditioner(index_t n) noexcept
      : LinearOperator<T>(n, n, MemorySpace::kHost) {}
  /**
   * @brief Moves the order (for derived classes).
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  Preconditioner(Preconditioner&& other) noexcept = default;
  /**
   * @brief Moves the order (for derived classes).
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  Preconditioner& operator=(Preconditioner&& other) noexcept = default;

  /**
   * @brief @f$z = M x@f$.
   * @param[in] x @f$n@f$ contiguous host elements.
   * @param[out] z @f$n@f$ contiguous host elements, not overlapping
   *   @f$x@f$.
   * @return OK, or a failure (an allocation; Chebyshev: its operator's).
   * @ingroup imce_kernels
   */
  // Pure virtual: there is no definition that an instantiation could omit.
  // NOLINTNEXTLINE(portability-template-virtual-member-function)
  [[nodiscard]] virtual Status Solve(const T* x, T* z) const noexcept = 0;

 private:
  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept final {
    if (transpose) {
      return Status(ErrorCode::kInvalidArgument,
                    "a preconditioner does not apply its transpose");
    }
    const index_t n = this->rows();
    Result<Array<T, 1>> in = internal_precondition::HostArray<T>(n);
    if (!in.ok()) {
      return in.status();
    }
    Result<Array<T, 1>> out = internal_precondition::HostArray<T>(n);
    if (!out.ok()) {
      return out.status();
    }
    T* const input = in->view().data();
    for (index_t i = 0; i < n; ++i) {
      input[i] = x(i);
    }
    T* const output = out->view().data();
    Status solved = Solve(input, output);
    if (!solved.ok()) {
      return solved;
    }
    for (index_t i = 0; i < n; ++i) {
      const T scaled = beta == T{0} ? T{0} : beta * y(i);
      y(i) = (alpha * output[i]) + scaled;
    }
    return Status::Ok();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    const index_t n = this->rows();
    Result<Array<T, 1>> unit = internal_precondition::HostArray<T>(n);
    if (!unit.ok()) {
      return unit.status();
    }
    Result<Array<T, 1>> column = internal_precondition::HostArray<T>(n);
    if (!column.ok()) {
      return column.status();
    }
    Result<Array<T, 1>> diagonal = internal_precondition::HostArray<T>(n);
    if (!diagonal.ok()) {
      return diagonal.status();
    }
    T* const e = unit->view().data();
    T* const c = column->view().data();
    T* const g = diagonal->view().data();
    for (index_t j = 0; j < n; ++j) {
      e[j] = T{1};
      Status solved = Solve(e, c);
      if (!solved.ok()) {
        return solved;
      }
      g[j] = c[j];
      e[j] = T{0};
    }
    for (index_t j = 0; j < n; ++j) {
      d(j) = g[j];
    }
    return Status::Ok();
  }
};

/**
 * @brief Jacobi: @f$M = D^{-1}@f$, applied as @f$z_i = x_i / a_{ii}@f$ (one
 *   correctly rounded division per element).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class JacobiPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  JacobiPreconditioner(JacobiPreconditioner&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  JacobiPreconditioner& operator=(JacobiPreconditioner&& other) noexcept =
      default;
  /**
   * @brief Not copyable: it owns its storage.
   * @ingroup imce_kernels
   */
  JacobiPreconditioner(const JacobiPreconditioner&) = delete;
  /**
   * @brief Not copyable: it owns its storage.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  JacobiPreconditioner& operator=(const JacobiPreconditioner&) = delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~JacobiPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z_i = x_i / a_{ii}@f$.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const T* const d = diagonal_.view().data();
    for (index_t i = 0; i < this->rows(); ++i) {
      z[i] = x[i] / d[i];
    }
    return Status::Ok();
  }

 private:
  JacobiPreconditioner(index_t n, Array<T, 1>&& diagonal) noexcept
      : Preconditioner<T>(n), diagonal_(std::move(diagonal)) {}

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    const T* const diagonal = diagonal_.view().data();
    for (index_t i = 0; i < this->rows(); ++i) {
      d(i) = T{1} / diagonal[i];
    }
    return Status::Ok();
  }

  template <OperatorScalar U>
  friend Result<JacobiPreconditioner<U>> MakeJacobi(
      const CsrMatrix<U>& a, PreconditionerReport* report) noexcept;

  Array<T, 1> diagonal_;
};

/**
 * @brief Makes the Jacobi preconditioner @f$M = D^{-1}@f$ of `a`.
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[out] report The report, or null (see the file).
 * @return The preconditioner, a refusal (see the file), or
 *   ErrorCode::kNumerical with PreconditionerFailure::kZeroDiagonal at the
 *   first row whose diagonal entry is zero or not stored.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<JacobiPreconditioner<T>> MakeJacobi(
    const CsrMatrix<T>& a, PreconditionerReport* report = nullptr) noexcept {
  if (Status checked = internal_precondition::CheckMatrix<T>(a);
      !checked.ok()) {
    return checked;
  }
  const internal_precondition::HostCsr<T> m = internal_precondition::Raw(a);
  Result<Array<T, 1>> diagonal = internal_precondition::HostArray<T>(m.n);
  if (!diagonal.ok()) {
    return diagonal.status();
  }
  T* const d = diagonal->view().data();
  for (index_t i = 0; i < m.n; ++i) {
    const index_t k = internal_precondition::FindDiagonal(m, i);
    if (k < 0 || m.values[k] == T{0}) {
      return internal_precondition::Failed(
          report, PreconditionerFailure::kZeroDiagonal, i,
          "Jacobi: a diagonal entry is zero or not stored");
    }
    d[i] = m.values[k];
  }
  internal_precondition::Succeeded(report, m.n);
  return JacobiPreconditioner<T>(m.n, std::move(diagonal).value());
}

/**
 * @brief The options of MakeBlockJacobi().
 * @ingroup imce_kernels
 */
struct BlockJacobiOptions {
  /// The block order @f$s@f$, 1 to kMaxBlockJacobiSize: the blocks are the
  /// rows and columns @f$[k s, \min((k + 1) s, n))@f$ (the last one may be
  /// smaller).
  std::int64_t block_size = 4;
};

/**
 * @brief Block Jacobi: @f$M = \mathrm{blockdiag}(A_{kk})^{-1}@f$, each
 *   diagonal block held as its dense LU factors with partial pivoting
 *   (@f$P A_{kk} = L U@f$, the pivot of a column the first entry of
 *   largest magnitude) and applied by the permutation and two triangular
 *   solves.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class BlockJacobiPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  BlockJacobiPreconditioner(BlockJacobiPreconditioner&& other) noexcept =
      default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  BlockJacobiPreconditioner& operator=(
      BlockJacobiPreconditioner&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its storage.
   * @ingroup imce_kernels
   */
  BlockJacobiPreconditioner(const BlockJacobiPreconditioner&) = delete;
  /**
   * @brief Not copyable: it owns its storage.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  BlockJacobiPreconditioner& operator=(const BlockJacobiPreconditioner&) =
      delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~BlockJacobiPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = \mathrm{blockdiag}(A_{kk})^{-1} x@f$, block by block.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    const T* const lu = factors_.view().data();
    const index_t* const pivot = pivots_.view().data();
    index_t offset = 0;
    for (index_t start = 0; start < n; start += size_) {
      const index_t b = n - start < size_ ? n - start : size_;
      const T* const f = lu + offset;
      T* const w = z + start;
      for (index_t i = 0; i < b; ++i) {
        w[i] = x[start + i];
      }
      for (index_t i = 0; i < b; ++i) {
        const index_t p = pivot[start + i];
        const T held = w[i];
        w[i] = w[p];
        w[p] = held;
      }
      for (index_t i = 1; i < b; ++i) {
        for (index_t j = 0; j < i; ++j) {
          w[i] -= f[i + (j * b)] * w[j];
        }
      }
      for (index_t i = b - 1; i >= 0; --i) {
        for (index_t j = i + 1; j < b; ++j) {
          w[i] -= f[i + (j * b)] * w[j];
        }
        w[i] /= f[i + (i * b)];
      }
      offset += b * b;
    }
    return Status::Ok();
  }

 private:
  BlockJacobiPreconditioner(index_t n, index_t size, Array<T, 1>&& factors,
                            Array<index_t, 1>&& pivots) noexcept
      : Preconditioner<T>(n),
        size_(size),
        factors_(std::move(factors)),
        pivots_(std::move(pivots)) {}

  template <OperatorScalar U>
  friend Result<BlockJacobiPreconditioner<U>> MakeBlockJacobi(
      const CsrMatrix<U>& a, const BlockJacobiOptions& options,
      PreconditionerReport* report) noexcept;

  index_t size_ = 1;
  Array<T, 1> factors_;
  Array<index_t, 1> pivots_;
};

namespace internal_precondition {

/**
 * @brief Factors one dense block in place by columns, @f$P B = L U@f$ with
 *   partial pivoting (the first entry of largest magnitude), recording the
 *   row exchanged with each step.
 * @tparam T An OperatorScalar.
 * @param[in,out] f The @f$b \times b@f$ block by columns; the factors.
 * @param[in] b The order.
 * @param[out] pivot The row exchanged at each step (block-local).
 * @return The first step with an exactly zero pivot, or @f$-1@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t FactorBlock(T* f, index_t b, index_t* pivot) noexcept {
  for (index_t c = 0; c < b; ++c) {
    index_t p = c;
    for (index_t r = c + 1; r < b; ++r) {
      if (std::fabs(f[r + (c * b)]) > std::fabs(f[p + (c * b)])) {
        p = r;
      }
    }
    pivot[c] = p;
    if (f[p + (c * b)] == T{0}) {
      return c;
    }
    for (index_t j = 0; j < b; ++j) {
      const T held = f[c + (j * b)];
      f[c + (j * b)] = f[p + (j * b)];
      f[p + (j * b)] = held;
    }
    for (index_t r = c + 1; r < b; ++r) {
      f[r + (c * b)] /= f[c + (c * b)];
    }
    for (index_t j = c + 1; j < b; ++j) {
      for (index_t r = c + 1; r < b; ++r) {
        f[r + (j * b)] -= f[r + (c * b)] * f[c + (j * b)];
      }
    }
  }
  return -1;
}

}  // namespace internal_precondition

/**
 * @brief Makes the block Jacobi preconditioner of `a` with blocks of order
 *   BlockJacobiOptions::block_size.
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[in] options The block order.
 * @param[out] report The report, or null (see the file).
 * @return The preconditioner; a refusal (see the file; a block order
 *   outside 1 to kMaxBlockJacobiSize: ErrorCode::kInvalidArgument); or
 *   ErrorCode::kNumerical with PreconditionerFailure::kZeroPivot at the row
 *   (block start plus step) of the first exactly zero pivot.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<BlockJacobiPreconditioner<T>> MakeBlockJacobi(
    const CsrMatrix<T>& a, const BlockJacobiOptions& options,
    PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  if (options.block_size < 1 || options.block_size > kMaxBlockJacobiSize) {
    return Status(ErrorCode::kInvalidArgument,
                  "block Jacobi: the block order must be 1 to 4096");
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  const index_t s = options.block_size;
  // The blocks hold at most n s entries (the sum of b^2 with b <= s).
  Result<index_t> bound = ip::Product(m.n, s);
  if (!bound.ok()) {
    return bound.status();
  }
  index_t stored = 0;
  for (index_t start = 0; start < m.n; start += s) {
    const index_t b = m.n - start < s ? m.n - start : s;
    stored += b * b;
  }
  Result<Array<T, 1>> factors = ip::HostArray<T>(stored);
  if (!factors.ok()) {
    return factors.status();
  }
  Result<Array<index_t, 1>> pivots = ip::HostArray<index_t>(m.n);
  if (!pivots.ok()) {
    return pivots.status();
  }
  T* const f = factors->view().data();
  index_t offset = 0;
  for (index_t start = 0; start < m.n; start += s) {
    const index_t b = m.n - start < s ? m.n - start : s;
    for (index_t i = 0; i < b; ++i) {
      for (index_t k = m.offsets[start + i]; k < m.offsets[start + i + 1];
           ++k) {
        const index_t j = m.columns[k] - start;
        if (j >= 0 && j < b) {
          f[offset + i + (j * b)] = m.values[k];
        }
      }
    }
    const index_t zero =
        ip::FactorBlock(f + offset, b, pivots->view().data() + start);
    if (zero >= 0) {
      return ip::Failed(report, PreconditionerFailure::kZeroPivot, start + zero,
                        "block Jacobi: a block is singular");
    }
    offset += b * b;
  }
  ip::Succeeded(report, stored);
  return BlockJacobiPreconditioner<T>(m.n, s, std::move(factors).value(),
                                      std::move(pivots).value());
}

/**
 * @brief The options of MakeSsor().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct SsorOptions {
  /// The relaxation @f$\omega@f$, @f$0 < \omega < 2@f$ and in the numeric
  /// domain (@f$\omega = 1@f$: symmetric Gauss-Seidel).
  T omega = T{1};
};

/**
 * @brief SSOR: @f$M = \omega(2-\omega)(D+\omega U)^{-1} D (D+\omega
 *   L)^{-1}@f$, applied as the forward solve
 *   @f$w_i = (x_i - \omega \sum_{j<i} a_{ij} w_j) / a_{ii}@f$, @f$v_i =
 *   a_{ii} w_i@f$, the backward solve @f$t_i = (v_i - \omega \sum_{j>i}
 *   a_{ij} t_j) / a_{ii}@f$ and @f$z = \omega(2-\omega) t@f$ (sums in the
 *   stored order). For a symmetric @f$A@f$ with positive diagonal,
 *   @f$M@f$ is symmetric, and positive definite when @f$A@f$ is.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class SsorPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  SsorPreconditioner(SsorPreconditioner&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  SsorPreconditioner& operator=(SsorPreconditioner&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its storage.
   * @ingroup imce_kernels
   */
  SsorPreconditioner(const SsorPreconditioner&) = delete;
  /**
   * @brief Not copyable: it owns its storage.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  SsorPreconditioner& operator=(const SsorPreconditioner&) = delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~SsorPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = M x@f$ by the two sweeps (see the class).
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    const index_t* const o = offsets_.view().data();
    const index_t* const c = columns_.view().data();
    const T* const v = values_.view().data();
    const index_t* const d = diagonal_.view().data();
    for (index_t i = 0; i < n; ++i) {
      T sum = T{0};
      for (index_t k = o[i]; k < d[i]; ++k) {
        sum += v[k] * z[c[k]];
      }
      z[i] = (x[i] - (omega_ * sum)) / v[d[i]];
    }
    for (index_t i = 0; i < n; ++i) {
      z[i] = v[d[i]] * z[i];
    }
    for (index_t i = n - 1; i >= 0; --i) {
      T sum = T{0};
      for (index_t k = d[i] + 1; k < o[i + 1]; ++k) {
        sum += v[k] * z[c[k]];
      }
      z[i] = (z[i] - (omega_ * sum)) / v[d[i]];
    }
    const T factor = omega_ * (T{2} - omega_);
    for (index_t i = 0; i < n; ++i) {
      z[i] = factor * z[i];
    }
    return Status::Ok();
  }

 private:
  SsorPreconditioner(index_t n, T omega, Array<index_t, 1>&& offsets,
                     Array<index_t, 1>&& columns, Array<T, 1>&& values,
                     Array<index_t, 1>&& diagonal) noexcept
      : Preconditioner<T>(n),
        omega_(omega),
        offsets_(std::move(offsets)),
        columns_(std::move(columns)),
        values_(std::move(values)),
        diagonal_(std::move(diagonal)) {}

  template <OperatorScalar U>
  friend Result<SsorPreconditioner<U>> MakeSsor(
      const CsrMatrix<U>& a, const SsorOptions<U>& options,
      PreconditionerReport* report) noexcept;

  T omega_ = T{1};
  Array<index_t, 1> offsets_;
  Array<index_t, 1> columns_;
  Array<T, 1> values_;
  Array<index_t, 1> diagonal_;
};

/**
 * @brief Makes the SSOR preconditioner of `a` with relaxation
 *   SsorOptions::omega (a copy of the matrix is kept).
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[in] options The relaxation.
 * @param[out] report The report, or null (see the file).
 * @return The preconditioner; a refusal (see the file; @f$\omega@f$ outside
 *   @f$(0, 2)@f$ or the numeric domain: ErrorCode::kInvalidArgument); or
 *   ErrorCode::kNumerical with PreconditionerFailure::kZeroDiagonal at the
 *   first row whose diagonal entry is zero or not stored.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<SsorPreconditioner<T>> MakeSsor(
    const CsrMatrix<T>& a, const SsorOptions<T>& options,
    PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  if (!InOperatorDomain(options.omega) || !(options.omega > T{0}) ||
      !(options.omega < T{2})) {
    return Status(ErrorCode::kInvalidArgument,
                  "SSOR: omega must be in (0, 2) and the numeric domain");
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  const index_t count = m.offsets[m.n];
  Result<Array<index_t, 1>> offsets = ip::HostArray<index_t>(m.n + 1);
  Result<Array<index_t, 1>> columns = ip::HostArray<index_t>(count);
  Result<Array<T, 1>> values = ip::HostArray<T>(count);
  Result<Array<index_t, 1>> diagonal = ip::HostArray<index_t>(m.n);
  for (const Status& s : {offsets.status(), columns.status(), values.status(),
                          diagonal.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  for (index_t i = 0; i < m.n; ++i) {
    const index_t k = ip::FindDiagonal(m, i);
    if (k < 0 || m.values[k] == T{0}) {
      return ip::Failed(report, PreconditionerFailure::kZeroDiagonal, i,
                        "SSOR: a diagonal entry is zero or not stored");
    }
    diagonal->view().data()[i] = k;
  }
  for (index_t i = 0; i <= m.n; ++i) {
    offsets->view().data()[i] = m.offsets[i];
  }
  for (index_t k = 0; k < count; ++k) {
    columns->view().data()[k] = m.columns[k];
    values->view().data()[k] = m.values[k];
  }
  ip::Succeeded(report, count);
  return SsorPreconditioner<T>(m.n, options.omega, std::move(offsets).value(),
                               std::move(columns).value(),
                               std::move(values).value(),
                               std::move(diagonal).value());
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_PRECONDITION_H_
