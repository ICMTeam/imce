// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Compositions of operators (linear_operator.h): sums
 *   @f$aA + bB@f$, products @f$AB@f$, shifts @f$A + \sigma I@f$ and block
 *   operators, of any operators in one memory space.
 *
 * A composite operator refers to its operands (it does not own them: they
 * must outlive it and must not move) and evaluates, after the checks of
 * LinearOperator::Apply():
 *
 * - SumOperator: @f$y \leftarrow (\alpha a)\,\mathrm{op}(A) x + \beta y@f$,
 *   then @f$y \leftarrow (\alpha b)\,\mathrm{op}(B) x + y@f$; its diagonal
 *   is @f$a\,\mathrm{diag}(A) + b\,\mathrm{diag}(B)@f$, formed element by
 *   element as @f$b\,t_i + a\,d_i@f$ (@f$a\,d_i@f$ is taken as 0, without
 *   reading @f$d_i@f$, when @f$a = 0@f$). It refuses @f$\alpha a@f$ or
 *   @f$\alpha b@f$ outside the numeric domain (CheckScale()).
 * - ProductOperator: @f$t \leftarrow B x@f$, @f$y \leftarrow \alpha A t +
 *   \beta y@f$, and for the transpose @f$t \leftarrow A^T x@f$,
 *   @f$y \leftarrow \alpha B^T t + \beta y@f$, with a temporary @f$t@f$ of
 *   the inner extent; its diagonal is probed with the unit vectors
 *   (@f$\min(m, n)@f$ applications of @f$A@f$ and of @f$B@f$).
 * - ShiftOperator (square @f$A@f$): @f$y \leftarrow \alpha\,\mathrm{op}(A)
 *   x + \beta y@f$, then @f$y_i \leftarrow (\alpha\sigma) x_i + y_i@f$; its
 *   diagonal is @f$\mathrm{diag}(A) + \sigma@f$. It refuses
 *   @f$\alpha\sigma@f$ outside the numeric domain (CheckScale()).
 * - BlockOperator: a @f$p \times q@f$ grid of blocks @f$A_{IJ}@f$ of given
 *   row and column extents, a missing block being zero. For each block row
 *   @f$I@f$ of the output (block column for the transpose) it sets
 *   @f$y_I \leftarrow \beta y_I@f$ and adds
 *   @f$\alpha\,\mathrm{op}(A_{IJ}) x_J@f$ (@f$\alpha A_{JI}^T x_J@f$) for
 *   each present block, in increasing @f$J@f$. Its diagonal is zero except
 *   where it crosses a present block; where every present block the
 *   diagonal crosses starts at the same row and column (as when the row
 *   and column extents are the same list) it is read from those blocks'
 *   diagonals, and otherwise the whole operator is probed with the unit
 *   vectors.
 *
 * The factories refuse, before making anything, operands of different
 * spaces (ErrorCode::kMemoryAccess), extents that do not compose
 * (ErrorCode::kShape) and coefficients outside the numeric domain
 * (ErrorCode::kInvalidArgument).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_COMPOSITE_OPERATORS_H_
#define IMCE_KERNELS_ALGEBRA_COMPOSITE_OPERATORS_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce {

namespace internal_composite_operators {

/**
 * @brief The Transpose of a composite's operands.
 * @param[in] transpose Whether the composite is transposed.
 * @return Transpose::kTranspose or Transpose::kNo.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Transpose OpOf(bool transpose) noexcept {
  return transpose ? Transpose::kTranspose : Transpose::kNo;
}

/**
 * @brief Refuses two operands of different spaces.
 * @tparam T An OperatorScalar.
 * @param[in] a The first operand.
 * @param[in] b The second operand.
 * @return OK, or ErrorCode::kMemoryAccess.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckSameSpace(const LinearOperator<T>& a,
                                    const LinearOperator<T>& b) noexcept {
  if (a.space() != b.space()) {
    return Status(ErrorCode::kMemoryAccess,
                  "the operands must be in one memory space");
  }
  return Status::Ok();
}

/**
 * @brief The part @f$[o, o + n)@f$ of a vector.
 * @tparam View ArrayView or ReadOnlyArrayView of rank 1.
 * @param[in] v The vector.
 * @param[in] offset @f$o@f$.
 * @param[in] n @f$n@f$.
 * @return As Subview().
 * @ingroup imce_kernels
 */
template <class View>
[[nodiscard]] auto Part(const View& v, index_t offset, index_t n) noexcept
    -> decltype(Subview(v, std::array<index_t, 1>{}, Extents<1>{})) {
  Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  const std::array<index_t, 1> offsets{offset};
  return Subview(v, offsets, *extents);
}

}  // namespace internal_composite_operators

/**
 * @brief @f$aA + bB@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class SumOperator final : public LinearOperator<T> {
  SumOperator(T a, const LinearOperator<T>& first, T b,
              const LinearOperator<T>& second) noexcept
      : LinearOperator<T>(first.rows(), first.cols(), first.space()),
        a_(a),
        b_(b),
        first_(&first),
        second_(&second) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    // CheckScale() has accepted alpha a and alpha b.
    const T alpha_a = alpha * a_;
    const T alpha_b = alpha * b_;
    const Transpose op = internal_composite_operators::OpOf(transpose);
    Status first = first_->Apply(op, alpha_a, x, beta, y);
    if (!first.ok()) {
      return first;
    }
    return second_->Apply(op, alpha_b, x, T{1}, y);
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    Result<Array<T, 1>> t =
        internal_linear_operator::Temporary<T>(this->space(), d.extent(0));
    if (!t.ok()) {
      return t.status();
    }
    Result<Array<T, 1>> u =
        internal_linear_operator::Temporary<T>(this->space(), d.extent(0));
    if (!u.ok()) {
      return u.status();
    }
    // Both diagonals in temporaries: d is written only once both exist.
    Status first = first_->Diagonal(u->view());
    if (!first.ok()) {
      return first;
    }
    Status second = second_->Diagonal(t->view());
    if (!second.ok()) {
      return second;
    }
    Status combined = internal_linear_operator::Finish(
        internal_linear_operator::Axpby<T>(this->space(), b_, t->view(), a_,
                                           u->view()),
        this->space());
    if (!combined.ok()) {
      return combined;
    }
    return internal_linear_operator::Axpby<T>(this->space(), T{1}, u->view(),
                                              T{0}, d)
        .status();
  }

  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    const Transpose op = internal_composite_operators::OpOf(transpose);
    const T alpha_a = alpha * a_;
    const T alpha_b = alpha * b_;
    Status scalar =
        internal_linear_operator::CheckScalar(alpha_a, "alpha times a");
    if (!scalar.ok()) {
      return scalar;
    }
    Status scalar_b =
        internal_linear_operator::CheckScalar(alpha_b, "alpha times b");
    if (!scalar_b.ok()) {
      return scalar_b;
    }
    Status first = first_->CheckScale(op, alpha_a);
    if (!first.ok()) {
      return first;
    }
    return second_->CheckScale(op, alpha_b);
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return first_->SharesMemoryWith(v) || second_->SharesMemoryWith(v);
  }

  template <OperatorScalar U>
  friend Result<SumOperator<U>> MakeSumOperator(
      std::type_identity_t<U> a, const LinearOperator<U>& first,
      std::type_identity_t<U> b, const LinearOperator<U>& second) noexcept;

  T a_;
  T b_;
  const LinearOperator<T>* first_;
  const LinearOperator<T>* second_;
};

/**
 * @brief Makes @f$aA + bB@f$.
 * @tparam T An OperatorScalar.
 * @param[in] a @f$a@f$.
 * @param[in] first @f$A@f$; it must outlive the sum.
 * @param[in] b @f$b@f$.
 * @param[in] second @f$B@f$, of the extents of @f$A@f$; it must outlive
 *   the sum.
 * @return The sum; ErrorCode::kInvalidArgument for @f$a@f$ or @f$b@f$
 *   outside the numeric domain; ErrorCode::kShape for different extents;
 *   ErrorCode::kMemoryAccess for different spaces.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<SumOperator<T>> MakeSumOperator(
    std::type_identity_t<T> a, const LinearOperator<T>& first,
    std::type_identity_t<T> b, const LinearOperator<T>& second) noexcept {
  Status scalar = internal_linear_operator::CheckScalar(a, "a");
  if (!scalar.ok()) {
    return scalar;
  }
  Status scalar_b = internal_linear_operator::CheckScalar(b, "b");
  if (!scalar_b.ok()) {
    return scalar_b;
  }
  if (first.rows() != second.rows() || first.cols() != second.cols()) {
    return Status(ErrorCode::kShape, "the terms of a sum have one shape");
  }
  Status space = internal_composite_operators::CheckSameSpace(first, second);
  if (!space.ok()) {
    return space;
  }
  return SumOperator<T>(a, first, b, second);
}

/**
 * @brief @f$AB@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class ProductOperator final : public LinearOperator<T> {
  ProductOperator(const LinearOperator<T>& left,
                  const LinearOperator<T>& right) noexcept
      : LinearOperator<T>(left.rows(), right.cols(), left.space()),
        left_(&left),
        right_(&right) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    Result<Array<T, 1>> t =
        internal_linear_operator::Temporary<T>(this->space(), left_->cols());
    if (!t.ok()) {
      return t.status();
    }
    const Transpose op = internal_composite_operators::OpOf(transpose);
    const LinearOperator<T>& inner = transpose ? *left_ : *right_;
    const LinearOperator<T>& outer = transpose ? *right_ : *left_;
    Status first = inner.Apply(op, T{1}, x, T{0}, t->view());
    if (!first.ok()) {
      return first;
    }
    return outer.Apply(op, alpha, t->view(), beta, y);
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    return internal_linear_operator::ProbeDiagonal<T>(*this, d);
  }

  // As ApplyChecked(): the inner factor with 1, the outer with alpha.
  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    const Transpose op = internal_composite_operators::OpOf(transpose);
    const LinearOperator<T>& inner = transpose ? *left_ : *right_;
    const LinearOperator<T>& outer = transpose ? *right_ : *left_;
    Status checked = inner.CheckScale(op, T{1});
    if (!checked.ok()) {
      return checked;
    }
    return outer.CheckScale(op, alpha);
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return left_->SharesMemoryWith(v) || right_->SharesMemoryWith(v);
  }

  template <OperatorScalar U>
  friend Result<ProductOperator<U>> MakeProductOperator(
      const LinearOperator<U>& left, const LinearOperator<U>& right) noexcept;

  const LinearOperator<T>* left_;
  const LinearOperator<T>* right_;
};

/**
 * @brief Makes @f$AB@f$.
 * @tparam T An OperatorScalar.
 * @param[in] left @f$A@f$, @f$m \times k@f$; it must outlive the product.
 * @param[in] right @f$B@f$, @f$k \times n@f$; it must outlive the product.
 * @return The product; ErrorCode::kShape when the columns of @f$A@f$ are
 *   not the rows of @f$B@f$; ErrorCode::kMemoryAccess for different spaces.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<ProductOperator<T>> MakeProductOperator(
    const LinearOperator<T>& left, const LinearOperator<T>& right) noexcept {
  if (left.cols() != right.rows()) {
    return Status(ErrorCode::kShape,
                  "the columns of the left factor are the rows of the right");
  }
  Status space = internal_composite_operators::CheckSameSpace(left, right);
  if (!space.ok()) {
    return space;
  }
  return ProductOperator<T>(left, right);
}

/**
 * @brief @f$A + \sigma I@f$ for a square @f$A@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class ShiftOperator final : public LinearOperator<T> {
  ShiftOperator(const LinearOperator<T>& a, T sigma) noexcept
      : LinearOperator<T>(a.rows(), a.cols(), a.space()),
        a_(&a),
        sigma_(sigma) {}

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    // CheckScale() has accepted alpha sigma.
    const T alpha_sigma = alpha * sigma_;
    Status applied = a_->Apply(internal_composite_operators::OpOf(transpose),
                               alpha, x, beta, y);
    if (!applied.ok()) {
      return applied;
    }
    return internal_linear_operator::Axpby<T>(this->space(), alpha_sigma, x,
                                              T{1}, y)
        .status();
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    Status diagonal = a_->Diagonal(d);
    if (!diagonal.ok()) {
      return diagonal;
    }
    return internal_linear_operator::AddScalar<T>(this->space(), sigma_, d)
        .status();
  }

  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    Status scalar = internal_linear_operator::CheckScalar(alpha * sigma_,
                                                          "alpha times sigma");
    if (!scalar.ok()) {
      return scalar;
    }
    return a_->CheckScale(internal_composite_operators::OpOf(transpose), alpha);
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return a_->SharesMemoryWith(v);
  }

  template <OperatorScalar U>
  friend Result<ShiftOperator<U>> MakeShiftOperator(
      const LinearOperator<U>& a, std::type_identity_t<U> sigma) noexcept;

  const LinearOperator<T>* a_;
  T sigma_;
};

/**
 * @brief Makes @f$A + \sigma I@f$.
 * @tparam T An OperatorScalar.
 * @param[in] a @f$A@f$, square; it must outlive the shift.
 * @param[in] sigma @f$\sigma@f$.
 * @return The shift; ErrorCode::kInvalidArgument for @f$\sigma@f$ outside
 *   the numeric domain; ErrorCode::kShape for a matrix that is not square.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<ShiftOperator<T>> MakeShiftOperator(
    const LinearOperator<T>& a, std::type_identity_t<T> sigma) noexcept {
  Status scalar = internal_linear_operator::CheckScalar(sigma, "sigma");
  if (!scalar.ok()) {
    return scalar;
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape, "a shift needs a square operator");
  }
  return ShiftOperator<T>(a, sigma);
}

/**
 * @brief A @f$p \times q@f$ grid of operators, a missing block being zero
 *   (see the file).
 *
 * Holds its extents and the addresses of its blocks in tables (the tables
 * are allocated by std::vector: a failure to allocate them terminates).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class BlockOperator final : public LinearOperator<T> {
 public:
  /**
   * @brief The block rows @f$p@f$.
   * @return @f$p@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t block_rows() const noexcept {
    return static_cast<index_t>(row_offsets_.size()) - 1;
  }
  /**
   * @brief The block columns @f$q@f$.
   * @return @f$q@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t block_cols() const noexcept {
    return static_cast<index_t>(col_offsets_.size()) - 1;
  }

 private:
  BlockOperator(MemorySpace space, std::vector<index_t> row_offsets,
                std::vector<index_t> col_offsets,
                std::vector<const LinearOperator<T>*> blocks) noexcept
      : LinearOperator<T>(row_offsets.back(), col_offsets.back(), space),
        row_offsets_(std::move(row_offsets)),
        col_offsets_(std::move(col_offsets)),
        blocks_(std::move(blocks)) {}

  [[nodiscard]] const LinearOperator<T>* Block(index_t i,
                                               index_t j) const noexcept {
    return blocks_[static_cast<std::size_t>((i * block_cols()) + j)];
  }

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    const std::vector<index_t>& out = transpose ? col_offsets_ : row_offsets_;
    const std::vector<index_t>& in = transpose ? row_offsets_ : col_offsets_;
    const auto outputs = static_cast<index_t>(out.size()) - 1;
    const auto inputs = static_cast<index_t>(in.size()) - 1;
    const auto o = [](const std::vector<index_t>& v, index_t k) {
      return v[static_cast<std::size_t>(k)];
    };
    for (index_t r = 0; r < outputs; ++r) {
      Result<ArrayView<T, 1>> y_r = internal_composite_operators::Part(
          y, o(out, r), o(out, r + 1) - o(out, r));
      if (!y_r.ok()) {
        return y_r.status();
      }
      Launched scaled =
          internal_linear_operator::Scale<T>(this->space(), beta, *y_r);
      if (!scaled.ok()) {
        return scaled.status();
      }
      for (index_t c = 0; c < inputs; ++c) {
        const LinearOperator<T>* block = transpose ? Block(c, r) : Block(r, c);
        if (block == nullptr) {
          continue;
        }
        Result<ReadOnlyArrayView<T, 1>> x_c =
            internal_composite_operators::Part(x, o(in, c),
                                               o(in, c + 1) - o(in, c));
        if (!x_c.ok()) {
          return x_c.status();
        }
        Status applied =
            block->Apply(internal_composite_operators::OpOf(transpose), alpha,
                         *x_c, T{1}, *y_r);
        if (!applied.ok()) {
          return applied;
        }
      }
    }
    return Status::Ok();
  }

  // Whether the diagonal crosses block (i, j), and whether it crosses it
  // on the block's own diagonal.
  [[nodiscard]] bool Crosses(index_t i, index_t j) const noexcept {
    const index_t r = row_offsets_[static_cast<std::size_t>(i)];
    const index_t r_end = row_offsets_[static_cast<std::size_t>(i + 1)];
    const index_t c = col_offsets_[static_cast<std::size_t>(j)];
    const index_t c_end = col_offsets_[static_cast<std::size_t>(j + 1)];
    return (r > c ? r : c) < (r_end < c_end ? r_end : c_end);
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    const auto at = [](const std::vector<index_t>& v, index_t k) {
      return v[static_cast<std::size_t>(k)];
    };
    for (index_t i = 0; i < block_rows(); ++i) {
      for (index_t j = 0; j < block_cols(); ++j) {
        if (Block(i, j) != nullptr && Crosses(i, j) &&
            at(row_offsets_, i) != at(col_offsets_, j)) {
          // Off the block's own diagonal: probe the whole operator.
          return internal_linear_operator::ProbeDiagonal<T>(*this, d);
        }
      }
    }
    // Formed in a temporary: d is written only once every block diagonal
    // exists.
    Result<Array<T, 1>> e =
        internal_linear_operator::Temporary<T>(this->space(), d.extent(0));
    if (!e.ok()) {
      return e.status();
    }
    Status zeroed = internal_linear_operator::Finish(
        internal_linear_operator::Scale<T>(this->space(), T{0}, e->view()),
        this->space());
    if (!zeroed.ok()) {
      return zeroed;
    }
    for (index_t i = 0; i < block_rows(); ++i) {
      for (index_t j = 0; j < block_cols(); ++j) {
        const LinearOperator<T>* block = Block(i, j);
        if (block == nullptr || !Crosses(i, j)) {
          continue;
        }
        const index_t n =
            block->rows() < block->cols() ? block->rows() : block->cols();
        Result<ArrayView<T, 1>> part = internal_composite_operators::Part(
            e->view(), at(row_offsets_, i), n);
        if (!part.ok()) {
          return part.status();
        }
        Status diagonal = block->Diagonal(*part);
        if (!diagonal.ok()) {
          return diagonal;
        }
      }
    }
    return internal_linear_operator::Axpby<T>(this->space(), T{1}, e->view(),
                                              T{0}, d)
        .status();
  }

  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    for (const LinearOperator<T>* block : blocks_) {
      if (block != nullptr) {
        Status checked = block->CheckScale(
            internal_composite_operators::OpOf(transpose), alpha);
        if (!checked.ok()) {
          return checked;
        }
      }
    }
    return Status::Ok();
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return std::ranges::any_of(blocks_, [&v](const LinearOperator<T>* block) {
      return block != nullptr && block->SharesMemoryWith(v);
    });
  }

  template <OperatorScalar U>
  friend Result<BlockOperator<U>> MakeBlockOperator(
      MemorySpace space, std::span<const index_t> row_extents,
      std::span<const index_t> col_extents,
      std::span<const LinearOperator<U>* const> blocks) noexcept;

  std::vector<index_t> row_offsets_;
  std::vector<index_t> col_offsets_;
  std::vector<const LinearOperator<T>*> blocks_;
};

namespace internal_composite_operators {

/**
 * @brief The offsets @f$0, e_0, e_0 + e_1, \ldots@f$ of a list of extents.
 * @param[in] extents The extents.
 * @param[out] offsets The offsets, one more than the extents.
 * @return OK; ErrorCode::kInvalidArgument for a negative extent;
 *   ErrorCode::kOverflow when the sum does not fit index_t.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status OffsetsOf(std::span<const index_t> extents,
                                      std::vector<index_t>& offsets) noexcept {
  offsets.assign(1, 0);
  for (const index_t e : extents) {
    if (e < 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "a block extent must not be negative");
    }
    if (e > std::numeric_limits<index_t>::max() - offsets.back()) {
      return Status(ErrorCode::kOverflow,
                    "the block extents do not sum within index_t");
    }
    offsets.push_back(offsets.back() + e);
  }
  return Status::Ok();
}

}  // namespace internal_composite_operators

/**
 * @brief Makes a block operator.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of the operator and of every block.
 * @param[in] row_extents The rows of each block row, @f$p@f$ values.
 * @param[in] col_extents The columns of each block column, @f$q@f$ values.
 * @param[in] blocks The @f$pq@f$ blocks by rows (block @f$(I, J)@f$ at
 *   @f$Iq + J@f$), null for a zero block; each must outlive the operator.
 * @return The operator; ErrorCode::kInvalidArgument for a `space` outside
 *   its enumerators or a negative extent; ErrorCode::kOverflow when the
 *   extents do not sum within index_t; ErrorCode::kShape for a number of
 *   blocks other than @f$pq@f$ or a block of other extents than its row
 *   and column; ErrorCode::kMemoryAccess for a block in another space.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<BlockOperator<T>> MakeBlockOperator(
    MemorySpace space, std::span<const index_t> row_extents,
    std::span<const index_t> col_extents,
    std::span<const LinearOperator<T>* const> blocks) noexcept {
  if (space != MemorySpace::kHost && space != MemorySpace::kDevice) {
    return Status(ErrorCode::kInvalidArgument,
                  "a MemorySpace outside its enumerators");
  }
  std::vector<index_t> rows;
  std::vector<index_t> cols;
  Status row_offsets =
      internal_composite_operators::OffsetsOf(row_extents, rows);
  if (!row_offsets.ok()) {
    return row_offsets;
  }
  Status col_offsets =
      internal_composite_operators::OffsetsOf(col_extents, cols);
  if (!col_offsets.ok()) {
    return col_offsets;
  }
  const std::size_t p = row_extents.size();
  const std::size_t q = col_extents.size();
  if ((q != 0 && p > blocks.size() / q) || blocks.size() != p * q) {
    return Status(ErrorCode::kShape, "a block grid needs p times q blocks");
  }
  for (std::size_t i = 0; i < p; ++i) {
    for (std::size_t j = 0; j < q; ++j) {
      const LinearOperator<T>* block = blocks[(i * q) + j];
      if (block == nullptr) {
        continue;
      }
      if (block->rows() != row_extents[i] || block->cols() != col_extents[j]) {
        return Status(ErrorCode::kShape,
                      "a block's extents differ from its row and column");
      }
      if (block->space() != space) {
        return Status(ErrorCode::kMemoryAccess,
                      "every block must be in the operator's space");
      }
    }
  }
  return BlockOperator<T>(
      space, std::move(rows), std::move(cols),
      std::vector<const LinearOperator<T>*>(blocks.begin(), blocks.end()));
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_COMPOSITE_OPERATORS_H_
