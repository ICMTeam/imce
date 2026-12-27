// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The linear operator interface of kernels.algebra: one abstract type
 *   through which solvers apply dense, banded, sparse and matrix-free
 *   operators and their compositions, in host or device memory.
 *
 * A LinearOperator of scalar type `T` (`float` or `double`) is an
 * @f$m \times n@f$ real matrix @f$A@f$ that lives in one memory space. It
 * offers
 *
 * - Apply(): @f$y \leftarrow \alpha\,\mathrm{op}(A) x + \beta y@f$ with
 *   @f$\mathrm{op}(A) = A@f$ for Transpose::kNo and @f$A^T@f$ for
 *   Transpose::kTranspose and Transpose::kConjugateTranspose (the same for a
 *   real matrix);
 * - Diagonal(): the @f$\min(m, n)@f$ elements @f$A_{ii}@f$.
 *
 * The concrete operators are in matrix_operators.h (dense, banded, sparse
 * and callback) and composite_operators.h (sums, products, shifts and block
 * operators).
 *
 * **Conventions of Apply().** After the checks below:
 *
 * - when @f$y@f$ is empty nothing is done;
 * - when @f$\alpha = 0@f$, or when the inner extent (@f$n@f$ for
 *   Transpose::kNo, @f$m@f$ otherwise) is 0, @f$y@f$ is set to
 *   @f$\beta y@f$ and neither @f$A@f$ nor @f$x@f$ is read (unlike the
 *   Reference BLAS, an empty inner extent still scales @f$y@f$);
 * - @f$\beta = 0@f$ sets @f$y@f$ without reading it (a NaN in @f$y@f$ does
 *   not reach the result), and @f$\alpha = 0@f$ with @f$\beta = 1@f$ leaves
 *   @f$y@f$ unchanged.
 *
 * **Checks.** Before any work, writing nothing, Apply() refuses
 * with ErrorCode::kInvalidArgument a Transpose outside its enumerators,
 * @f$\alpha@f$ or @f$\beta@f$ outside the numeric domain (below), and
 * @f$x@f$ and @f$y@f$ whose memory spans overlap (judged on the spans of
 * the views, so interleaved views are refused too); with ErrorCode::kShape
 * extents of @f$x@f$ or @f$y@f$ that do not agree with
 * @f$\mathrm{op}(A)@f$; with ErrorCode::kMemoryAccess an @f$x@f$ or
 * @f$y@f$ outside space(). Diagonal() refuses with ErrorCode::kShape a
 * @f$d@f$ of another extent than @f$\min(m, n)@f$ and with
 * ErrorCode::kMemoryAccess a @f$d@f$ outside space(). Both refuse, with
 * ErrorCode::kInvalidArgument, an output (@f$y@f$ or @f$d@f$) whose memory
 * span overlaps memory the operator reads (SharesMemoryWith(): the matrices
 * a dense or banded operator views and, recursively, those of every
 * operand of a composite; a sparse operator holds copies nobody else can
 * reach; a callback's memory is not
 * known to the operator, so an output its functions read is the caller's
 * to avoid). Before any work Apply() also refuses, with
 * ErrorCode::kInvalidArgument, an @f$\alpha@f$ for which a scalar the
 * operator or any operand nested in it would form (for instance
 * @f$\alpha a@f$ of a sum) is outside the numeric domain (CheckScale()).
 *
 * **Numeric domain.** A scalar parameter (@f$\alpha@f$, @f$\beta@f$ and
 * the coefficients of sums and shifts) must be zero or finite of magnitude
 * in @f$[2^{-500}, 2^{500}]@f$ for `double` and @f$[2^{-60}, 2^{60}]@f$ for
 * `float` (InOperatorDomain()); it is refused otherwise. The elements of
 * the matrices and vectors are a precondition, not scanned: outside the
 * domain the result is unspecified but memory-safe.
 *
 * **Completion and failures.** Apply() and Diagonal() complete before they
 * return, on the device too (they wait with Fence()). After the checks a
 * call can still fail: an allocation of a temporary (ErrorCode::kAllocation),
 * the device (ErrorCode::kUnavailable without one or in a translation unit
 * not compiled by the device compiler, which device work needs as
 * ParallelFor() states; ErrorCode::kProvider), a callback's own status
 * (returned unchanged). The output is then unspecified, except where an
 * operator states otherwise. Diagonal() leaves @f$d@f$ unchanged when a
 * callback's function or a probing application fails (probes and
 * composite diagonals are formed in temporaries and copied at the end).
 *
 * **Accuracy.** The operators evaluate the formulas their documentation
 * states with the routines of foundation.linalg and foundation.sparse;
 * results are rounded as those routines and the stated formulas round them
 * (backward stable, not exact), provided no intermediate result overflows
 * or underflows. In-domain data can still make a partial sum leave the
 * range of `T` (for instance many products near @f$2^{120}@f$ in `float`);
 * there the result is unspecified but memory-safe, and no range-safe or
 * scaled evaluation is done (the Intermediates rule of the numeric domain,
 * docs/OS.md).
 *
 * **Translation units.** The operators are templates whose device work
 * goes through ParallelFor() and the routines of foundation.linalg and
 * foundation.sparse. Device work needs the operator's code compiled by the
 * device compiler (as ParallelFor() states); compiled otherwise, a device
 * operator's Apply() and Diagonal() return ErrorCode::kUnavailable. As
 * parallel.h explains for any inline caller, a program must not link
 * translation units of both kinds that instantiate the same operator
 * templates: the linker could keep either definition. The tests of this
 * module build each test program from one kind only.
 *
 * **Lifetimes.** An operator does not own the memory it views (the dense
 * and banded matrices) nor the operators it composes: they must outlive it
 * and must not move while it is used. Apply() and Diagonal() are const and
 * keep no state between calls; the temporaries they need are allocated per
 * call.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_LINEAR_OPERATOR_H_
#define IMCE_KERNELS_ALGEBRA_LINEAR_OPERATOR_H_

#include <cmath>
#include <concepts>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief The scalar types of the operator interface: `float` and `double`.
 * @tparam T The candidate type.
 * @ingroup imce_kernels
 */
template <class T>
concept OperatorScalar = std::same_as<T, float> || std::same_as<T, double>;

/**
 * @brief Whether a scalar parameter is in the numeric domain of the
 *   operator interface: zero, or finite with magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$ (`double`) or @f$[2^{-60}, 2^{60}]@f$
 *   (`float`).
 * @tparam T An OperatorScalar.
 * @param[in] value The scalar.
 * @return `true` when it is in the domain.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] bool InOperatorDomain(T value) noexcept {
  if (value == T{0}) {
    return true;
  }
  if (!std::isfinite(value)) {
    return false;
  }
  constexpr int kExponent = std::same_as<T, double> ? 500 : 60;
  const T magnitude = std::fabs(value);
  return magnitude >= std::ldexp(T{1}, -kExponent) &&
         magnitude <= std::ldexp(T{1}, kExponent);
}

namespace internal_linear_operator {

/**
 * @brief Refuses a scalar parameter outside the numeric domain.
 * @tparam T An OperatorScalar.
 * @param[in] value The scalar.
 * @param[in] what Its name in the message.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckScalar(T value, const char* what) noexcept {
  if (InOperatorDomain(value)) {
    return Status::Ok();
  }
  return Status(ErrorCode::kInvalidArgument,
                std::string(what) +
                    " is outside the numeric domain of the operator "
                    "interface");
}

/**
 * @brief Whether the memory spans of two views share an address.
 * @tparam A A view type with data() and layout().
 * @tparam B A view type with data() and layout().
 * @param[in] a The first view.
 * @param[in] b The second view.
 * @return `true` when both are non-empty and their spans overlap.
 * @ingroup imce_kernels
 */
template <class A, class B>
[[nodiscard]] bool Overlap(const A& a, const B& b) noexcept {
  const index_t span_a = a.layout().required_span();
  const index_t span_b = b.layout().required_span();
  if (span_a == 0 || span_b == 0) {
    return false;
  }
  const auto* first_a = static_cast<const void*>(a.data());
  const auto* first_b = static_cast<const void*>(b.data());
  const auto* end_a = static_cast<const void*>(a.data() + span_a);
  const auto* end_b = static_cast<const void*>(b.data() + span_b);
  const std::less<> less;
  return less(first_a, end_b) && less(first_b, end_a);
}

/**
 * @brief @f$y \leftarrow \beta y@f$, without reading @f$y@f$ when
 *   @f$\beta = 0@f$ and doing nothing when @f$\beta = 1@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of @f$y@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched Scale(MemorySpace space, T beta, ArrayView<T, 1> y) noexcept {
  if (beta == T{1}) {
    return Launched(Status::Ok());
  }
  return ParallelFor(space, y.extent(0), {y.elements()},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       y(i) = beta == T{0} ? T{0} : beta * y(i);
                     });
}

/**
 * @brief @f$y \leftarrow \alpha x + \beta y@f$ element by element, without
 *   reading @f$y@f$ when @f$\beta = 0@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of the views.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of the extent of @f$y@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched Axpby(MemorySpace space, T alpha, ReadOnlyArrayView<T, 1> x, T beta,
               ArrayView<T, 1> y) noexcept {
  return ParallelFor(space, y.extent(0), {y.elements()},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       const T scaled = beta == T{0} ? T{0} : beta * y(i);
                       y(i) = (alpha * x(i)) + scaled;
                     });
}

/**
 * @brief @f$d_i \leftarrow d_i + \sigma@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of @f$d@f$.
 * @param[in] sigma @f$\sigma@f$.
 * @param[in,out] d @f$d@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched AddScalar(MemorySpace space, T sigma, ArrayView<T, 1> d) noexcept {
  return ParallelFor(space, d.extent(0), {d.elements()},
                     [=] IMCE_HOST_DEVICE(index_t i) { d(i) = d(i) + sigma; });
}

/**
 * @brief Sets @f$e@f$ to the unit vector @f$e_j@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of @f$e@f$.
 * @param[in] j The index of the one.
 * @param[out] e @f$e@f$.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched SetUnit(MemorySpace space, index_t j, ArrayView<T, 1> e) noexcept {
  return ParallelFor(
      space, e.extent(0), {e.elements()},
      [=] IMCE_HOST_DEVICE(index_t i) { e(i) = i == j ? T{1} : T{0}; });
}

/**
 * @brief @f$d_j \leftarrow c_j@f$.
 * @tparam T An OperatorScalar.
 * @param[in] space The space of the views.
 * @param[in] c @f$c@f$, with more than @f$j@f$ elements.
 * @param[in] j The index.
 * @param[in,out] d @f$d@f$, with more than @f$j@f$ elements.
 * @return As ParallelFor().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
Launched Pick(MemorySpace space, ReadOnlyArrayView<T, 1> c, index_t j,
              ArrayView<T, 1> d) noexcept {
  return ParallelFor(space, 1, {d.elements()},
                     [=] IMCE_HOST_DEVICE(index_t /*unused*/) { d(j) = c(j); });
}

/**
 * @brief A vector of `n` elements in `space` (zero).
 * @tparam T An OperatorScalar.
 * @param[in] space The space.
 * @param[in] n The extent, at least 0.
 * @return The array, or the failure of CreateArray().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Array<T, 1>> Temporary(MemorySpace space,
                                            index_t n) noexcept {
  Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<T, 1>(space, *extents);
}

/**
 * @brief The first failure of a launch and the wait that follows it.
 * @param[in] launched The launch.
 * @param[in] space Its space.
 * @return OK, the launch's failure, or the failure Fence() reports.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Finish(const Launched& launched,
                                   MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return launched.status();
  }
  Status fenced = Fence(space);
  if (!launched.ok()) {
    return launched.status();
  }
  return fenced;
}

}  // namespace internal_linear_operator

/**
 * @brief An @f$m \times n@f$ real matrix in one memory space, seen through
 *   Apply() and Diagonal() (see the file for the conventions, the checks
 *   and the numeric domain).
 *
 * Apply() and Diagonal() check their arguments, handle the cases the
 * conventions fix (an empty output, @f$\alpha = 0@f$, an empty inner
 * extent), call the derived class's ApplyChecked() or DiagonalChecked() and
 * wait for device work. Derived classes are made by factory functions that
 * validate their data and return a Result.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class LinearOperator {
 public:
  /**
   * @brief Destroys the operator (not what it views or composes).
   * @ingroup imce_kernels
   */
  virtual ~LinearOperator() = default;

  /**
   * @brief The rows @f$m@f$.
   * @return @f$m \ge 0@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t rows() const noexcept { return rows_; }
  /**
   * @brief The columns @f$n@f$.
   * @return @f$n \ge 0@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] index_t cols() const noexcept { return cols_; }
  /**
   * @brief The memory space of the operator and of the vectors it takes.
   * @return The space.
   * @ingroup imce_kernels
   */
  [[nodiscard]] MemorySpace space() const noexcept { return space_; }

  /**
   * @brief @f$y \leftarrow \alpha\,\mathrm{op}(A) x + \beta y@f$ (see the
   *   file for the conventions and the checks).
   * @param[in] trans @f$\mathrm{op}@f$.
   * @param[in] alpha @f$\alpha@f$.
   * @param[in] x @f$x@f$, of @f$n@f$ elements (@f$m@f$ when transposed).
   * @param[in] beta @f$\beta@f$.
   * @param[in,out] y @f$y@f$, of @f$m@f$ elements (@f$n@f$ when
   *   transposed).
   * @return OK once the work has completed, a refusal, or a failure after
   *   the checks (see the file).
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Apply(Transpose trans, T alpha,
                             const ReadOnlyArrayView<T, 1>& x, T beta,
                             const ArrayView<T, 1>& y) const noexcept {
    Status checked = CheckApply(trans, alpha, x, beta, y);
    if (!checked.ok()) {
      return checked;
    }
    if (SharesMemoryWith(y)) {
      return Status(ErrorCode::kInvalidArgument,
                    "y must not share memory with what the operator reads");
    }
    const bool transpose = trans != Transpose::kNo;
    const index_t inner = transpose ? rows_ : cols_;
    if (y.extent(0) == 0 || (alpha == T{0} && beta == T{1})) {
      return Status::Ok();
    }
    if (alpha == T{0} || inner == 0) {
      return internal_linear_operator::Finish(
          internal_linear_operator::Scale<T>(space_, beta, y), space_);
    }
    Status scaled = CheckScale(trans, alpha);
    if (!scaled.ok()) {
      return scaled;
    }
    Status applied = ApplyChecked(transpose, alpha, x, beta, y);
    Status fenced = space_ == MemorySpace::kHost ? Status::Ok() : Fence(space_);
    return applied.ok() ? fenced : applied;
  }

  /**
   * @brief Writes the diagonal @f$d_i = A_{ii}@f$,
   *   @f$0 \le i < \min(m, n)@f$.
   * @param[out] d @f$d@f$, of @f$\min(m, n)@f$ elements in space().
   * @return OK once the work has completed, a refusal, or a failure after
   *   the checks (see the file).
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Diagonal(const ArrayView<T, 1>& d) const noexcept {
    if (d.extent(0) != (rows_ < cols_ ? rows_ : cols_)) {
      return Status(ErrorCode::kShape,
                    "a diagonal has min(rows, cols) elements");
    }
    if (d.space() != space_) {
      return Status(ErrorCode::kMemoryAccess,
                    "a diagonal must be in the space of its operator");
    }
    if (SharesMemoryWith(d)) {
      return Status(ErrorCode::kInvalidArgument,
                    "d must not share memory with what the operator reads");
    }
    if (d.extent(0) == 0) {
      return Status::Ok();
    }
    Status written = DiagonalChecked(d);
    Status fenced = space_ == MemorySpace::kHost ? Status::Ok() : Fence(space_);
    return written.ok() ? fenced : written;
  }

  /**
   * @brief Refuses an @f$\alpha@f$ for which Apply() with `trans` would
   *   form a scalar outside the numeric domain: @f$\alpha@f$ itself, and
   *   for a composite every scalar it forms from @f$\alpha@f$ in that
   *   orientation and, recursively, those its operands would form. Where
   *   Apply() does no work on the operator (@f$\alpha = 0@f$, or an empty
   *   output or inner extent of @f$\mathrm{op}(A)@f$), only @f$\alpha@f$
   *   itself is checked, so an operand Apply() skips is not checked.
   * @param[in] trans @f$\mathrm{op}@f$, as for Apply().
   * @param[in] alpha @f$\alpha@f$.
   * @return OK, or ErrorCode::kInvalidArgument.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status CheckScale(Transpose trans, T alpha) const noexcept {
    Status own = internal_linear_operator::CheckScalar(alpha, "alpha");
    if (!own.ok()) {
      return own;
    }
    const bool transpose = trans != Transpose::kNo;
    const index_t outer = transpose ? cols_ : rows_;
    const index_t inner = transpose ? rows_ : cols_;
    if (alpha == T{0} || outer == 0 || inner == 0) {
      return Status::Ok();
    }
    return ScaleChecked(transpose, alpha);
  }

  /**
   * @brief Whether the memory span of `v` overlaps memory the operator
   *   reads: the matrices a dense or banded operator views and,
   *   recursively, those of the operands of a composite (a sparse
   *   operator's copies are its own; a callback's memory is not known:
   *   `false`).
   * @param[in] v The view.
   * @return `true` on an overlap.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool SharesMemoryWith(const ArrayView<T, 1>& v) const noexcept {
    return SharesMemoryChecked(v);
  }

 protected:
  /**
   * @brief Sets the shape and the space.
   * @param[in] rows @f$m \ge 0@f$.
   * @param[in] cols @f$n \ge 0@f$.
   * @param[in] space The space.
   * @ingroup imce_kernels
   */
  LinearOperator(index_t rows, index_t cols, MemorySpace space) noexcept
      : rows_(rows), cols_(cols), space_(space) {}
  /**
   * @brief Copies the shape and the space (for derived classes).
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  LinearOperator(const LinearOperator& other) noexcept = default;
  /**
   * @brief Moves the shape and the space (for derived classes).
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  LinearOperator(LinearOperator&& other) noexcept = default;
  /**
   * @brief Copies the shape and the space (for derived classes).
   * @param[in] other The source.
   * @return This operator.
   * @ingroup imce_kernels
   */
  LinearOperator& operator=(const LinearOperator& other) noexcept = default;
  /**
   * @brief Moves the shape and the space (for derived classes).
   * @param[in] other The source.
   * @return This operator.
   * @ingroup imce_kernels
   */
  LinearOperator& operator=(LinearOperator&& other) noexcept = default;

  /**
   * @brief The work of Apply() once its checks have passed and its special
   *   cases are handled: @f$\alpha \ne 0@f$, @f$x@f$ and @f$y@f$ non-empty,
   *   in space(), of the right extents and not overlapping. Device work
   *   may still run when it returns; Apply() waits for it.
   * @param[in] transpose Whether @f$\mathrm{op}(A) = A^T@f$.
   * @param[in] alpha @f$\alpha \ne 0@f$, in the domain.
   * @param[in] x @f$x@f$.
   * @param[in] beta @f$\beta@f$, in the domain.
   * @param[in,out] y @f$y@f$.
   * @return OK, or a failure after the checks.
   * @ingroup imce_kernels
   */
  // Pure virtual: there is no definition that an instantiation could omit.
  // NOLINTNEXTLINE(portability-template-virtual-member-function)
  [[nodiscard]] virtual Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept = 0;

  /**
   * @brief The work of Diagonal() once its checks have passed: @f$d@f$
   *   non-empty, of @f$\min(m, n)@f$ elements, in space().
   * @param[out] d @f$d@f$.
   * @return OK, or a failure after the checks.
   * @ingroup imce_kernels
   */
  // Pure virtual: there is no definition that an instantiation could omit.
  // NOLINTNEXTLINE(portability-template-virtual-member-function)
  [[nodiscard]] virtual Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept = 0;

  /**
   * @brief The part of CheckScale() after @f$\alpha@f$ itself: the scalars
   *   a composite forms and its operands' checks; OK by default.
   * @param[in] transpose Whether @f$\mathrm{op}(A) = A^T@f$.
   * @param[in] alpha @f$\alpha@f$, in the domain.
   * @return OK, or ErrorCode::kInvalidArgument.
   * @ingroup imce_kernels
   */
  [[nodiscard]] virtual Status ScaleChecked(bool transpose,
                                            T alpha) const noexcept {
    static_cast<void>(transpose);
    static_cast<void>(alpha);
    return Status::Ok();
  }

  /**
   * @brief The work of SharesMemoryWith(); `false` by default.
   * @param[in] v The view.
   * @return `true` on an overlap.
   * @ingroup imce_kernels
   */
  [[nodiscard]] virtual bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept {
    static_cast<void>(v);
    return false;
  }

 private:
  [[nodiscard]] Status CheckApply(Transpose trans, T alpha,
                                  const ReadOnlyArrayView<T, 1>& x, T beta,
                                  const ArrayView<T, 1>& y) const noexcept {
    if (trans != Transpose::kNo && trans != Transpose::kTranspose &&
        trans != Transpose::kConjugateTranspose) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Transpose outside its enumerators");
    }
    Status scalar = internal_linear_operator::CheckScalar(alpha, "alpha");
    if (!scalar.ok()) {
      return scalar;
    }
    Status scalar_beta = internal_linear_operator::CheckScalar(beta, "beta");
    if (!scalar_beta.ok()) {
      return scalar_beta;
    }
    const bool transpose = trans != Transpose::kNo;
    if (x.extent(0) != (transpose ? rows_ : cols_) ||
        y.extent(0) != (transpose ? cols_ : rows_)) {
      return Status(ErrorCode::kShape,
                    "the extents of x and y do not agree with op(A)");
    }
    if (x.space() != space_ || y.space() != space_) {
      return Status(ErrorCode::kMemoryAccess,
                    "x and y must be in the space of the operator");
    }
    if (internal_linear_operator::Overlap(x, y)) {
      return Status(ErrorCode::kInvalidArgument,
                    "x and y must not share memory");
    }
    return Status::Ok();
  }

  index_t rows_ = 0;
  index_t cols_ = 0;
  MemorySpace space_ = MemorySpace::kHost;
};

namespace internal_linear_operator {

/**
 * @brief The diagonal of any operator by probing: column @f$j@f$ of
 *   @f$A@f$ is @f$A e_j@f$, and @f$d_j@f$ is its element @f$j@f$; costs
 *   @f$\min(m, n)@f$ applications. The elements are gathered in a
 *   temporary and copied to @f$d@f$ only when every application has
 *   succeeded, so a failure leaves @f$d@f$ unchanged.
 * @tparam T An OperatorScalar.
 * @param[in] a The operator.
 * @param[out] d @f$d@f$, checked by LinearOperator::Diagonal().
 * @return OK, the failure of an allocation, of a launch or of an
 *   application.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status ProbeDiagonal(const LinearOperator<T>& a,
                                   const ArrayView<T, 1>& d) noexcept {
  const MemorySpace space = a.space();
  Result<Array<T, 1>> unit = Temporary<T>(space, a.cols());
  if (!unit.ok()) {
    return unit.status();
  }
  Result<Array<T, 1>> column = Temporary<T>(space, a.rows());
  if (!column.ok()) {
    return column.status();
  }
  Result<Array<T, 1>> probed = Temporary<T>(space, d.extent(0));
  if (!probed.ok()) {
    return probed.status();
  }
  for (index_t j = 0; j < d.extent(0); ++j) {
    Launched set = SetUnit<T>(space, j, unit->view());
    if (!set.ok()) {
      return set.status();
    }
    Status applied =
        a.Apply(Transpose::kNo, T{1}, unit->view(), T{0}, column->view());
    if (!applied.ok()) {
      return applied;
    }
    Status picked =
        Finish(Pick<T>(space, column->view(), j, probed->view()), space);
    if (!picked.ok()) {
      return picked;
    }
  }
  return Axpby<T>(space, T{1}, probed->view(), T{0}, d).status();
}

}  // namespace internal_linear_operator

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_LINEAR_OPERATOR_H_
