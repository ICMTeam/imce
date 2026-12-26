// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The concrete operators of the operator interface
 *   (linear_operator.h): dense, banded and sparse matrices and matrix-free
 *   callbacks, in host or device memory.
 *
 * - DenseOperator views an @f$m \times n@f$ matrix stored by columns and
 *   applies it with Gemv() of foundation.linalg.
 * - BandedOperator views a band matrix in the band storage of xGBMV
 *   (element @f$(i, j)@f$ at row @f$k_u + i - j@f$ of column @f$j@f$) and
 *   applies it with Gbmv(); storage outside the band is not read.
 * - SparseOperator owns a CSR matrix and its transpose, made once by
 *   SparseTranspose() of foundation.sparse, and applies them with
 *   SparseMv().
 * - CallbackOperator calls a function for @f$\mathrm{op}(A) x@f$ and,
 *   optionally, one for the diagonal.
 *
 * The diagonal of a dense, banded or sparse operator is read from its
 * storage (the stored element @f$(i, i)@f$ of a CSR row, or 0 when the row
 * stores none); a callback without a diagonal function is probed with the
 * unit vectors, which costs @f$\min(m, n)@f$ applications.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_MATRIX_OPERATORS_H_
#define IMCE_KERNELS_ALGEBRA_MATRIX_OPERATORS_H_

#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas2.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce {

namespace internal_matrix_operators {

/**
 * @brief Refuses a rank-2 view that is not stored by columns (the layout
 *   Gemv() and Gbmv() take).
 * @tparam T An OperatorScalar.
 * @param[in] a The view.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckByColumns(const ReadOnlyArrayView<T, 2>& a) noexcept {
  const index_t rows = a.extent(0);
  const index_t cols = a.extent(1);
  if (rows > 1 && a.layout().stride(0) != 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "a matrix must be stored by columns (stride 1 down a "
                  "column)");
  }
  if (cols > 1 && a.layout().stride(1) < rows) {
    return Status(ErrorCode::kInvalidArgument,
                  "a matrix's leading dimension is below its rows");
  }
  return Status::Ok();
}

/**
 * @brief @f$d_i \leftarrow A_{ii}@f$ for a dense matrix.
 * @tparam T An OperatorScalar.
 * @param[in] space The space.
 * @param[in] a @f$A@f$.
 * @param[out] d @f$d@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched DenseDiagonal(MemorySpace space, ReadOnlyArrayView<T, 2> a,
                       ArrayView<T, 1> d) noexcept {
  return ParallelFor(space, d.extent(0), {d.elements()},
                     [=] IMCE_HOST_DEVICE(index_t i) { d(i) = a(i, i); });
}

/**
 * @brief @f$d_j \leftarrow A_{jj}@f$ for a band matrix in band storage,
 *   where @f$A_{jj}@f$ is row @f$k_u@f$ of column @f$j@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space.
 * @param[in] ku @f$k_u@f$.
 * @param[in] ab The band storage.
 * @param[out] d @f$d@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched BandDiagonal(MemorySpace space, index_t ku, ReadOnlyArrayView<T, 2> ab,
                      ArrayView<T, 1> d) noexcept {
  return ParallelFor(space, d.extent(0), {d.elements()},
                     [=] IMCE_HOST_DEVICE(index_t j) { d(j) = ab(ku, j); });
}

/**
 * @brief @f$d_r \leftarrow A_{rr}@f$ for a CSR matrix: the stored element
 *   of row @f$r@f$ in column @f$r@f$, or 0.
 * @tparam T An OperatorScalar.
 * @param[in] space The space.
 * @param[in] offsets The row offsets.
 * @param[in] indices The column indices.
 * @param[in] values The values.
 * @param[out] d @f$d@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched SparseDiagonal(MemorySpace space,
                        ReadOnlyArrayView<index_t, 1> offsets,
                        ReadOnlyArrayView<index_t, 1> indices,
                        ReadOnlyArrayView<T, 1> values,
                        ArrayView<T, 1> d) noexcept {
  return ParallelFor(space, d.extent(0), {d.elements()},
                     [=] IMCE_HOST_DEVICE(index_t r) {
                       T value{0};
                       for (index_t k = offsets(r); k < offsets(r + 1); ++k) {
                         if (indices(k) == r) {
                           value = values(k);
                         }
                       }
                       d(r) = value;
                     });
}

/**
 * @brief Holds a function object and gives it a move assignment (by
 *   destroying and move-constructing), which a lambda with captures does
 *   not have, so that the operator holding it can be a Result value.
 * @tparam F A nothrow move-constructible function object type.
 * @ingroup imce_kernels
 */
template <class F>
class Held {
 public:
  /**
   * @brief Takes the function object.
   * @param[in] f The function object.
   * @ingroup imce_kernels
   */
  explicit Held(F f) noexcept : f_(std::move(f)) {}
  /**
   * @brief Moves the function object.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  Held(Held&& other) noexcept = default;
  /**
   * @brief Replaces the function object by a move of `other`'s.
   * @param[in] other The source.
   * @return This holder.
   * @ingroup imce_kernels
   */
  Held& operator=(Held&& other) noexcept {
    if (this != &other) {
      std::destroy_at(&f_);
      std::construct_at(&f_, std::move(other.f_));
    }
    return *this;
  }
  /**
   * @brief Not copyable.
   * @ingroup imce_kernels
   */
  Held(const Held&) = delete;
  /**
   * @brief Not copyable.
   * @return This holder.
   * @ingroup imce_kernels
   */
  Held& operator=(const Held&) = delete;
  /**
   * @brief Destroys the function object.
   * @ingroup imce_kernels
   */
  ~Held() = default;
  /**
   * @brief The function object.
   * @return It.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const F& get() const noexcept { return f_; }

 private:
  F f_;
};

}  // namespace internal_matrix_operators

/**
 * @brief A dense @f$m \times n@f$ matrix stored by columns, viewed (not
 *   owned); applied with Gemv().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class DenseOperator final : public LinearOperator<T> {
 public:
  /**
   * @brief The viewed matrix.
   * @return The view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const ReadOnlyArrayView<T, 2>& matrix() const noexcept {
    return a_;
  }

 private:
  explicit DenseOperator(const ReadOnlyArrayView<T, 2>& a) noexcept
      : LinearOperator<T>(a.extent(0), a.extent(1), a.space()), a_(a) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    return Gemv<T>(transpose ? Transpose::kTranspose : Transpose::kNo, alpha,
                   a_, x, beta, y)
        .status();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    return internal_matrix_operators::DenseDiagonal<T>(this->space(), a_, d)
        .status();
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return internal_linear_operator::Overlap(a_, v);
  }

  template <OperatorScalar U>
  friend Result<DenseOperator<U>> MakeDenseOperator(
      const std::type_identity_t<ReadOnlyArrayView<U, 2>>& a) noexcept;

  ReadOnlyArrayView<T, 2> a_;
};

/**
 * @brief Makes the operator of a dense matrix.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix, @f$m \times n@f$, stored by columns, in any
 *   space; it must outlive the operator.
 * @return The operator; ErrorCode::kInvalidArgument when @f$A@f$ is not
 *   stored by columns.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<DenseOperator<T>> MakeDenseOperator(
    const std::type_identity_t<ReadOnlyArrayView<T, 2>>& a) noexcept {
  Status checked = internal_matrix_operators::CheckByColumns<T>(a);
  if (!checked.ok()) {
    return checked;
  }
  return DenseOperator<T>(a);
}

/**
 * @brief An @f$m \times n@f$ band matrix with @f$k_l@f$ sub- and @f$k_u@f$
 *   superdiagonals in the band storage of xGBMV, viewed (not owned);
 *   applied with Gbmv().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class BandedOperator final : public LinearOperator<T> {
 public:
  /**
   * @brief The viewed band storage.
   * @return The view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const ReadOnlyArrayView<T, 2>& storage() const noexcept {
    return ab_;
  }
  /**
   * @brief The subdiagonals @f$k_l@f$.
   * @return @f$k_l@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t lower() const noexcept { return kl_; }
  /**
   * @brief The superdiagonals @f$k_u@f$.
   * @return @f$k_u@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t upper() const noexcept { return ku_; }

 private:
  BandedOperator(index_t rows, index_t kl, index_t ku,
                 const ReadOnlyArrayView<T, 2>& ab) noexcept
      : LinearOperator<T>(rows, ab.extent(1), ab.space()),
        kl_(kl),
        ku_(ku),
        ab_(ab) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    return Gbmv<T>(transpose ? Transpose::kTranspose : Transpose::kNo,
                   this->rows(), kl_, ku_, alpha, ab_, x, beta, y)
        .status();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    return internal_matrix_operators::BandDiagonal<T>(this->space(), ku_, ab_,
                                                      d)
        .status();
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return internal_linear_operator::Overlap(ab_, v);
  }

  template <OperatorScalar U>
  friend Result<BandedOperator<U>> MakeBandedOperator(
      index_t rows, index_t kl, index_t ku,
      const std::type_identity_t<ReadOnlyArrayView<U, 2>>& ab) noexcept;

  index_t kl_ = 0;
  index_t ku_ = 0;
  ReadOnlyArrayView<T, 2> ab_;
};

/**
 * @brief Makes the operator of a band matrix.
 * @tparam T An OperatorScalar.
 * @param[in] rows @f$m@f$; the columns @f$n@f$ are those of `ab`.
 * @param[in] kl @f$k_l@f$.
 * @param[in] ku @f$k_u@f$.
 * @param[in] ab The band storage, stored by columns, with at least
 *   @f$k_l + k_u + 1@f$ rows, in any space; it must outlive the operator.
 * @return The operator; ErrorCode::kInvalidArgument for a negative `rows`,
 *   `kl` or `ku` or storage not by columns; ErrorCode::kShape when `ab`
 *   has fewer than @f$k_l + k_u + 1@f$ rows.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<BandedOperator<T>> MakeBandedOperator(
    index_t rows, index_t kl, index_t ku,
    const std::type_identity_t<ReadOnlyArrayView<T, 2>>& ab) noexcept {
  if (rows < 0 || kl < 0 || ku < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "rows and band counts must not be negative");
  }
  // kl + ku + 1 <= extent(0), decided without overflow.
  if (kl >= ab.extent(0) || ku >= ab.extent(0) - kl) {
    return Status(ErrorCode::kShape,
                  "band storage needs at least kl + ku + 1 rows");
  }
  Status checked = internal_matrix_operators::CheckByColumns<T>(ab);
  if (!checked.ok()) {
    return checked;
  }
  return BandedOperator<T>(rows, kl, ku, ab);
}

/**
 * @brief A CSR matrix and its transpose, owned; applied with SparseMv().
 *
 * Move-only (it owns its matrices); a moved-from operator must not be used.
 * It gives no access to its matrices, so the two cannot be changed apart.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class SparseOperator final : public LinearOperator<T> {
 public:
  /**
   * @brief Moves the operator.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  SparseOperator(SparseOperator&& other) noexcept = default;
  /**
   * @brief Moves the operator.
   * @param[in] other The source.
   * @return This operator.
   * @ingroup imce_kernels
   */
  SparseOperator& operator=(SparseOperator&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its matrices.
   * @ingroup imce_kernels
   */
  SparseOperator(const SparseOperator&) = delete;
  /**
   * @brief Not copyable: it owns its matrices.
   * @return This operator.
   * @ingroup imce_kernels
   */
  SparseOperator& operator=(const SparseOperator&) = delete;
  /**
   * @brief Destroys the operator and its matrices.
   * @ingroup imce_kernels
   */
  ~SparseOperator() override = default;

 private:
  SparseOperator(CsrMatrix<T>&& a, CsrMatrix<T>&& at) noexcept
      : LinearOperator<T>(a.rows(), a.cols(), a.space()),
        a_(std::move(a)),
        at_(std::move(at)) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    return SparseMv<T>(alpha, transpose ? at_ : a_, x, beta, y).status();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    return internal_matrix_operators::SparseDiagonal<T>(
               this->space(), a_.row_offsets(), a_.col_indices(), a_.values(),
               d)
        .status();
  }

  // The arrays of the matrix and of its transpose: a caller may still hold
  // views of the arrays it gave to MakeCsr().
  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    const auto shares = [&v](const CsrMatrix<T>* m) {
      return internal_linear_operator::Overlap(m->row_offsets(), v) ||
             internal_linear_operator::Overlap(m->col_indices(), v) ||
             internal_linear_operator::Overlap(m->values(), v);
    };
    return shares(&a_) || shares(&at_);
  }

  template <OperatorScalar U>
  friend Result<SparseOperator<U>> MakeSparseOperator(
      CsrMatrix<U>&& a) noexcept;

  CsrMatrix<T> a_;
  CsrMatrix<T> at_;
};

/**
 * @brief Makes the operator of a CSR matrix, taking it over, and forms its
 *   transpose (SparseTranspose() on the host; a device matrix is copied to
 *   the host for it and the transpose copied back).
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix, in any space; moved from on success, unchanged
 *   on a failure.
 * @return The operator; the failures of ToSpace() and SparseTranspose()
 *   (ErrorCode::kAllocation, ErrorCode::kOverflow, ErrorCode::kUnavailable,
 *   ErrorCode::kProvider).
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<SparseOperator<T>> MakeSparseOperator(
    CsrMatrix<T>&& a) noexcept {
  if (a.space() == MemorySpace::kHost) {
    Result<CsrMatrix<T>> at = SparseTranspose<T>(a);
    if (!at.ok()) {
      return at.status();
    }
    return SparseOperator<T>(std::move(a), std::move(at).value());
  }
  Result<CsrMatrix<T>> host = ToSpace(a, MemorySpace::kHost);
  if (!host.ok()) {
    return host.status();
  }
  Result<CsrMatrix<T>> host_at = SparseTranspose<T>(*host);
  if (!host_at.ok()) {
    return host_at.status();
  }
  Result<CsrMatrix<T>> at = ToSpace(*host_at, a.space());
  if (!at.ok()) {
    return at.status();
  }
  return SparseOperator<T>(std::move(a), std::move(at).value());
}

/**
 * @brief The diagonal argument of MakeCallbackOperator() for an operator
 *   without a diagonal function: its diagonal is probed.
 * @ingroup imce_kernels
 */
struct NoDiagonal {};

/**
 * @brief A nothrow move-constructible function `Status(Transpose op,
 *   const ReadOnlyArrayView<T, 1>& x, const ArrayView<T, 1>& y)` that
 *   writes @f$y = \mathrm{op}(A) x@f$.
 * @tparam F The function type.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <class F, class T>
concept OperatorApplyFunction =
    std::is_nothrow_move_constructible_v<F> &&
    std::invocable<const F&, Transpose, const ReadOnlyArrayView<T, 1>&,
                   const ArrayView<T, 1>&> &&
    std::convertible_to<std::invoke_result_t<const F&, Transpose,
                                             const ReadOnlyArrayView<T, 1>&,
                                             const ArrayView<T, 1>&>,
                        Status>;

/**
 * @brief A nothrow move-constructible function `Status(const ArrayView<T,
 *   1>& d)` that writes the diagonal, or NoDiagonal.
 * @tparam F The function type.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <class F, class T>
concept OperatorDiagonalFunction =
    std::same_as<F, NoDiagonal> ||
    (std::is_nothrow_move_constructible_v<F> &&
     std::invocable<const F&, const ArrayView<T, 1>&> &&
     std::convertible_to<std::invoke_result_t<const F&, const ArrayView<T, 1>&>,
                         Status>);

/**
 * @brief A matrix-free operator: Apply() calls a function for
 *   @f$t = \mathrm{op}(A) x@f$ and forms @f$y = \alpha t + \beta y@f$;
 *   Diagonal() calls a function or probes.
 *
 * The apply function receives Transpose::kNo or Transpose::kTranspose (for
 * Transpose::kConjugateTranspose too), @f$x@f$ and a temporary @f$t@f$ of
 * the output's extent in space(), zero on entry; the diagonal function
 * receives a temporary of @f$\min(m, n)@f$ elements. The functions are
 * called on the host with views in space(), must leave device work
 * complete when they return and must not throw. When a function returns a
 * failure, the call returns that Status unchanged and leaves @f$y@f$ (or
 * @f$d@f$) unchanged.
 * @tparam T An OperatorScalar.
 * @tparam ApplyFn An OperatorApplyFunction.
 * @tparam DiagonalFn An OperatorDiagonalFunction.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, OperatorApplyFunction<T> ApplyFn,
          OperatorDiagonalFunction<T> DiagonalFn>
class CallbackOperator final : public LinearOperator<T> {
  CallbackOperator(index_t rows, index_t cols, MemorySpace space, ApplyFn apply,
                   DiagonalFn diagonal) noexcept
      : LinearOperator<T>(rows, cols, space),
        apply_(std::move(apply)),
        diagonal_(std::move(diagonal)) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    Result<Array<T, 1>> t =
        internal_linear_operator::Temporary<T>(this->space(), y.extent(0));
    if (!t.ok()) {
      return t.status();
    }
    Status called = apply_.get()(
        transpose ? Transpose::kTranspose : Transpose::kNo, x, t->view());
    if (!called.ok()) {
      return called;
    }
    return internal_linear_operator::Axpby<T>(this->space(), alpha, t->view(),
                                              beta, y)
        .status();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    if constexpr (std::same_as<DiagonalFn, NoDiagonal>) {
      return internal_linear_operator::ProbeDiagonal<T>(*this, d);
    } else {
      Result<Array<T, 1>> t =
          internal_linear_operator::Temporary<T>(this->space(), d.extent(0));
      if (!t.ok()) {
        return t.status();
      }
      Status called = diagonal_.get()(t->view());
      if (!called.ok()) {
        return called;
      }
      return internal_linear_operator::Axpby<T>(this->space(), T{1}, t->view(),
                                                T{0}, d)
          .status();
    }
  }

  template <OperatorScalar U, OperatorApplyFunction<U> A,
            OperatorDiagonalFunction<U> D>
  friend Result<CallbackOperator<U, A, D>> MakeCallbackOperator(
      index_t rows, index_t cols, MemorySpace space, A apply,
      D diagonal) noexcept;

  internal_matrix_operators::Held<ApplyFn> apply_;
  internal_matrix_operators::Held<DiagonalFn> diagonal_;
};

/**
 * @brief Makes a matrix-free operator from an apply function and a
 *   diagonal function (or NoDiagonal).
 * @tparam T An OperatorScalar.
 * @tparam ApplyFn An OperatorApplyFunction.
 * @tparam DiagonalFn An OperatorDiagonalFunction.
 * @param[in] rows @f$m@f$.
 * @param[in] cols @f$n@f$.
 * @param[in] space The space of the vectors.
 * @param[in] apply The apply function.
 * @param[in] diagonal The diagonal function, or NoDiagonal.
 * @return The operator; ErrorCode::kInvalidArgument for a negative `rows`
 *   or `cols` or a `space` outside its enumerators.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, OperatorApplyFunction<T> ApplyFn,
          OperatorDiagonalFunction<T> DiagonalFn>
[[nodiscard]] Result<CallbackOperator<T, ApplyFn, DiagonalFn>>
MakeCallbackOperator(index_t rows, index_t cols, MemorySpace space,
                     ApplyFn apply, DiagonalFn diagonal) noexcept {
  if (rows < 0 || cols < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "rows and columns must not be negative");
  }
  if (space != MemorySpace::kHost && space != MemorySpace::kDevice) {
    return Status(ErrorCode::kInvalidArgument,
                  "a MemorySpace outside its enumerators");
  }
  return CallbackOperator<T, ApplyFn, DiagonalFn>(
      rows, cols, space, std::move(apply), std::move(diagonal));
}

/**
 * @brief Makes a matrix-free operator without a diagonal function (its
 *   diagonal is probed).
 * @tparam T An OperatorScalar.
 * @tparam ApplyFn An OperatorApplyFunction.
 * @param[in] rows @f$m@f$.
 * @param[in] cols @f$n@f$.
 * @param[in] space The space of the vectors.
 * @param[in] apply The apply function.
 * @return As the overload with a diagonal function.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, OperatorApplyFunction<T> ApplyFn>
[[nodiscard]] Result<CallbackOperator<T, ApplyFn, NoDiagonal>>
MakeCallbackOperator(index_t rows, index_t cols, MemorySpace space,
                     ApplyFn apply) noexcept {
  return MakeCallbackOperator<T, ApplyFn, NoDiagonal>(
      rows, cols, space, std::move(apply), NoDiagonal{});
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_MATRIX_OPERATORS_H_
