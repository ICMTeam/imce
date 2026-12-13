// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/dense/evaluate.h
/**
 * @file
 * @brief Generic element-wise operations on ArrayViews, executed in their
 *   memory space through ParallelFor and ParallelReduce: Fill, Transform,
 *   Assign, TransformReduce and Sum.
 *
 * Like the primitives of parallel.h, these templates are defined in the
 * inline namespace of the kind of translation unit (`device_compiled` under
 * the device compiler, `host_compiled` otherwise), so device work is
 * launched only from translation units compiled by the device compiler and
 * a device request from any other returns ErrorCode::kUnavailable after
 * its other checks. A caller that is itself inline or a template, in a
 * header both kinds of translation unit include, is defined out of line,
 * as parallel.h says.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_ELEMENT_WISE_H_
#define IMCE_FOUNDATION_ARRAY_ELEMENT_WISE_H_

#include <concepts>
#include <functional>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {
namespace internal_array {

/**
 * @brief The operand views of an element-wise operation, held by value so
 *   that device work can capture them.
 * @tparam Views The ArrayView types.
 * @ingroup imce_foundation
 */
template <class... Views>
struct Operands;

/**
 * @brief No operand left: calls `f` with the elements gathered.
 * @ingroup imce_foundation
 */
template <>
struct Operands<> {
  /**
   * @brief Calls `f(elements...)`.
   * @tparam F The callable.
   * @tparam Elements The element types gathered.
   * @param[in] f The callable.
   * @param[in] elements The elements.
   * @return What `f` returns.
   * @ingroup imce_foundation
   */
  template <class F, class... Elements>
  IMCE_HOST_DEVICE decltype(auto) Apply(F& f, index_t /*linear*/,
                                        const Elements&... elements) const {
    return f(elements...);
  }
};

/**
 * @brief The first operand and the others.
 * @tparam Head The first view type.
 * @tparam Rest The other view types.
 * @ingroup imce_foundation
 */
template <class Head, class... Rest>
struct Operands<Head, Rest...> {
  Head head;               ///< The first operand.
  Operands<Rest...> rest;  ///< The others.

  /**
   * @brief Calls `f` with the element numbered `linear` of each operand
   *   appended to `elements`.
   * @tparam F The callable.
   * @tparam Elements The element types gathered so far.
   * @param[in] f The callable.
   * @param[in] linear The element number (Layout::OffsetOfLinear()).
   * @param[in] elements The elements gathered so far.
   * @return What `f` returns.
   * @ingroup imce_foundation
   */
  template <class F, class... Elements>
  IMCE_HOST_DEVICE decltype(auto) Apply(F& f, index_t linear,
                                        const Elements&... elements) const {
    const auto& element = head.AtLinear(linear);
    return rest.Apply(f, linear, elements..., element);
  }
};

/**
 * @brief Holds `views` as Operands.
 * @return The operands.
 * @ingroup imce_foundation
 */
inline Operands<> MakeOperands() noexcept { return {}; }

/**
 * @brief Holds `head` and `rest` as Operands.
 * @tparam Head The first view type.
 * @tparam Rest The other view types.
 * @param[in] head The first view.
 * @param[in] rest The other views.
 * @return The operands.
 * @ingroup imce_foundation
 */
template <class Head, class... Rest>
Operands<Head, Rest...> MakeOperands(const Head& head,
                                     const Rest&... rest) noexcept {
  return {head, MakeOperands(rest...)};
}

/**
 * @brief Whether `in` shares memory with `out` without being exactly its
 *   elements (the same element type, first element and mapping).
 *
 * Judged on the spans the layouts reach: two strided views whose spans
 * interleave count as overlapping even when no element is shared.
 * @tparam T Element type of `out`.
 * @tparam U Element type of `in`.
 * @tparam Rank Number of dimensions.
 * @param[in] out The output view.
 * @param[in] in An operand view.
 * @return `true` when an element-wise operation must refuse the pair.
 * @ingroup imce_foundation
 */
template <BufferElement T, BufferElement U, rank_t Rank>
[[nodiscard]] bool OverlapsOtherwise(const ArrayView<T, Rank>& out,
                                     const ArrayView<U, Rank>& in) noexcept {
  if (out.size() == 0 || in.size() == 0) {
    return false;
  }
  if constexpr (std::same_as<T, U>) {
    if (out.data() == in.data() && out.layout().SameMapping(in.layout())) {
      return false;
    }
  }
  const auto* out_begin = reinterpret_cast<const unsigned char*>(out.data());
  const auto* in_begin = reinterpret_cast<const unsigned char*>(in.data());
  // The spans are inside allocations, so these ends are valid pointers.
  const auto* out_end = reinterpret_cast<const unsigned char*>(
      out.data() + out.layout().required_span());
  const auto* in_end = reinterpret_cast<const unsigned char*>(
      in.data() + in.layout().required_span());
  const std::less<> before;
  return before(out_begin, in_end) && before(in_begin, out_end);
}

/**
 * @brief Converts an element to `T`: the callable of Assign().
 * @tparam T The output element type.
 * @ingroup imce_foundation
 */
template <class T>
struct ConvertTo {
  /**
   * @brief The conversion.
   * @tparam U The input element type.
   * @param[in] value The element.
   * @return `static_cast<T>(value)`.
   * @ingroup imce_foundation
   */
  template <class U>
  IMCE_HOST_DEVICE T operator()(const U& value) const noexcept {
    return static_cast<T>(value);
  }
};

}  // namespace internal_array

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

/**
 * @brief Sets every element of `out` to `value`, in the space of `out`.
 *
 * Like ParallelFor, a device call may return before the work completes:
 * Fence() waits for it. The memory behind `out` must stay allocated until
 * it has.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * `T` must be copy-constructible (the work holds a copy of `value`) and
 * copy-assignable; a BufferElement need not be either.
 * @param[in] out The view to fill.
 * @param[in] value The value.
 * @return As ParallelFor (Launched).
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
  requires std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>
Launched Fill(const ArrayView<T, Rank>& out, T value) noexcept {
  const ArrayView<T, Rank> target = out;
  return ParallelFor(
      target.space(), target.size(), {target.elements()},
      [=] IMCE_HOST_DEVICE(index_t i) { target.AtLinear(i) = value; });
}

/**
 * @brief Sets each element of `out` to `f` of the elements of `in` at the
 *   same coordinates, in the space of `out`:
 *   @f$\mathrm{out}(c) = f(\mathrm{in}_1(c), \ldots)@f$.
 *
 * The views may have different layouts and element types; only their
 * extents must agree. An operand may be exactly `out` (the same element
 * type, first element and mapping: an in-place update) or share no memory
 * with it; any other overlap is refused. `f` is called as
 * `f(elements...)`, each element a `const` reference, and must read array
 * data only through these arguments: it captures values only, never a View
 * or ArrayView, because only the views passed here are checked to be in the
 * space of `out` (a captured view of another space is not detected). Its
 * result for a coordinate must depend only on these elements, not on
 * earlier calls or on which copy of `f` is called (device threads call
 * their own copies, in any order). It must also satisfy what ParallelFor
 * requires of its body
 * (IMCE_HOST_DEVICE in a translation unit compiled by the device compiler,
 * no exception); the coordinates are
 * visited in an unspecified order. A device call may return before the
 * work completes, as ParallelFor.
 * @tparam F The callable: a copy-constructible class type, a lambda or a
 *   function object (a function pointer would carry a host address into
 *   device work, so it is refused).
 * @tparam T Element type of `out`, assignable from `static_cast<T>` of
 *   what `f` returns.
 * @tparam Rank Number of dimensions.
 * @tparam In Element types of the operands.
 * @param[in] out The result.
 * @param[in] f The function of the elements.
 * @param[in] in The operands, none or more.
 * @return As ParallelFor (ErrorCode::kMemoryAccess when a view is not in
 *   the space of `out`); ErrorCode::kShape when the extents of an operand
 *   differ from those of `out`; ErrorCode::kInvalidArgument when an operand
 *   overlaps `out` without being exactly its elements.
 * @ingroup imce_foundation
 */
template <class F, BufferElement T, rank_t Rank, BufferElement... In>
  requires std::is_class_v<F> && std::copy_constructible<F> &&
           requires(F& f, T& target, const In&... elements) {
             target = static_cast<T>(f(elements...));
           }
Launched Transform(const ArrayView<T, Rank>& out, F f,
                   const ArrayView<In, Rank>&... in) noexcept {
  if (!((in.extents() == out.extents()) && ...)) {
    return Launched(Status(ErrorCode::kShape,
                           "an element-wise operation needs views of equal "
                           "extents"));
  }
  if ((internal_array::OverlapsOtherwise(out, in) || ...)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "an operand overlaps the output without being "
                           "its elements"));
  }
  const ArrayView<T, Rank> target = out;
  const auto operands = internal_array::MakeOperands(in...);
  return ParallelFor(
      target.space(), target.size(), {target.elements(), in.elements()...},
      [=] IMCE_HOST_DEVICE(index_t i) mutable {
        // mutable: `f` may have a non-const call operator.
        target.AtLinear(i) = static_cast<T>(operands.Apply(f, i));
      });
}

/**
 * @brief Copies the elements of `in` into `out`, coordinate by coordinate,
 *   converting each to `T`, in the space of `out`: the element-wise copy
 *   between two layouts of one space (Copy() of two Arrays moves data
 *   between spaces and needs one layout).
 * @tparam T Element type of `out`.
 * @tparam U Element type of `in`, convertible to `T`.
 * @tparam Rank Number of dimensions.
 * @param[in] out The result.
 * @param[in] in The source.
 * @return As Transform().
 * @ingroup imce_foundation
 */
template <BufferElement T, BufferElement U, rank_t Rank>
  requires requires(T& target, const U& element) {
    target = static_cast<T>(element);
  }
Launched Assign(const ArrayView<T, Rank>& out,
                const ArrayView<U, Rank>& in) noexcept {
  return Transform(out, internal_array::ConvertTo<T>{}, in);
}

/**
 * @brief The sum over all coordinates @f$c@f$ of
 *   @f$f(\mathrm{first}(c), \mathrm{rest}_1(c), \ldots)@f$, evaluated in
 *   the space of `first`.
 *
 * Completes before it returns, as ParallelReduce, whose order of
 * additions is unspecified: a sum that rounds may differ between spaces.
 * The requirements on `f` are those of Transform(): it reads array data
 * only through its arguments, its result for a coordinate depends only on
 * them, and it does not throw.
 * @tparam F The callable, a copy-constructible class type as for
 *   Transform(), returning a value convertible to `double`.
 * @tparam T Element type of `first`.
 * @tparam Rank Number of dimensions.
 * @tparam In Element types of the other operands.
 * @param[in] f The term.
 * @param[in] first The first operand; its space is where the sum runs.
 * @param[in] rest The other operands.
 * @return The sum (0 when there are no elements); ErrorCode::kShape when
 *   the extents of an operand differ from those of `first`; otherwise the
 *   failures of ParallelReduce.
 * @ingroup imce_foundation
 */
template <class F, BufferElement T, rank_t Rank, BufferElement... In>
  requires std::is_class_v<F> && std::copy_constructible<F> &&
           requires(F& f, const T& element, const In&... elements) {
             { f(element, elements...) } -> std::convertible_to<double>;
           }
[[nodiscard]] Result<double> TransformReduce(
    F f, const ArrayView<T, Rank>& first,
    const ArrayView<In, Rank>&... rest) noexcept {
  if (!((rest.extents() == first.extents()) && ...)) {
    return Status(ErrorCode::kShape,
                  "an element-wise reduction needs views of equal extents");
  }
  const auto operands = internal_array::MakeOperands(first, rest...);
  return ParallelReduce(first.space(), first.size(),
                        {first.elements(), rest.elements()...},
                        [=] IMCE_HOST_DEVICE(index_t i) mutable {
                          // mutable: `f` may have a non-const call operator.
                          return static_cast<double>(operands.Apply(f, i));
                        });
}

/**
 * @brief The sum of the elements of `view`, as `double`, evaluated in its
 *   space.
 * @tparam T Element type, convertible to `double`.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @return As TransformReduce().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
  requires requires(double& target, const T& element) {
    target = static_cast<double>(element);
  }
[[nodiscard]] Result<double> Sum(const ArrayView<T, Rank>& view) noexcept {
  return TransformReduce(internal_array::ConvertTo<double>{}, view);
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_ELEMENT_WISE_H_
