// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Rank-reducing slices, permutation and reshape of writable and
 *   read-only array views.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_SCALARS_VIEW_OPERATIONS_H_
#define IMCE_FOUNDATION_ARRAY_SCALARS_VIEW_OPERATIONS_H_

#include <array>
#include <concepts>
#include <span>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"

namespace imce {

namespace internal_view_operations {

/**
 * @brief The view of `layout` over the memory of `view` from offset
 *   `start`, in the space of `view`.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`.
 * @tparam NewRank Number of dimensions of `layout`.
 * @param[in] view The view whose memory is viewed.
 * @param[in] start The offset in `view` of the new view's offset 0, an
 *   offset `view` reaches when `layout` has elements.
 * @param[in] layout The layout, whose offsets from `start` all lie inside
 *   the span of `view`.
 * @return The view; null data when `layout` has no elements.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank, rank_t NewRank>
[[nodiscard]] Result<ArrayView<T, NewRank>> Over(
    const ArrayView<T, Rank>& view, index_t start,
    const Layout<NewRank>& layout) noexcept {
  if (layout.required_span() == 0) {
    return MakeArrayView(View<T>(nullptr, 0, view.space()), layout);
  }
  return MakeArrayView(
      View<T>(view.data() + start, layout.required_span(), view.space()),
      layout);
}

/**
 * @brief Applies `operation` to the writable view under `view` and makes
 *   the result read-only.
 * @tparam Operation A callable taking an ArrayView, returning a Result of
 *   an ArrayView.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The read-only view.
 * @param[in] operation The operation.
 * @return The read-only result, or the failure of `operation`.
 * @ingroup imce_foundation
 */
template <class Operation, BufferElement T, rank_t Rank>
[[nodiscard]] auto ReadOnly(const ReadOnlyArrayView<T, Rank>& view,
                            Operation operation) noexcept {
  auto result = operation(internal_read_only_view::Underlying(view));
  using ReadOnlyMade = decltype(AsReadOnly(*result));
  if (!result.ok()) {
    return Result<ReadOnlyMade>(result.status());
  }
  return Result<ReadOnlyMade>(AsReadOnly(*result));
}

}  // namespace internal_view_operations

/**
 * @brief The rank-reducing slice of `view` at coordinate `index` of
 *   dimension `dimension`: the view of rank `Rank - 1` whose element
 *   @f$(i_0, \ldots, i_{R-2})@f$ is the element of `view` with `index`
 *   inserted at position `dimension`.
 *
 * The remaining dimensions keep their order, extents and strides; the
 * slice views the same memory in the same space.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`, at least 2.
 * @param[in] view The view.
 * @param[in] dimension The dimension to fix, in [0, Rank).
 * @param[in] index The coordinate at which it is fixed, in
 *   [0, extent(dimension)).
 * @return The slice; ErrorCode::kInvalidArgument when `dimension` is not a
 *   dimension of `view`; ErrorCode::kIndex when `index` is outside its
 *   extent (so a dimension of extent 0 has no slice).
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
  requires(Rank >= 2)
[[nodiscard]] Result<ArrayView<T, Rank - 1>> Slice(
    const ArrayView<T, Rank>& view, rank_t dimension, index_t index) noexcept {
  if (dimension >= Rank) {
    return Status(ErrorCode::kInvalidArgument,
                  "a slice fixes a dimension the view does not have");
  }
  if (index < 0 || index >= view.extent(dimension)) {
    return Status(ErrorCode::kIndex, "a slice index is outside its extent");
  }
  std::array<extent_t, Rank - 1> extents{};
  LayoutStride<Rank - 1> strides{};
  rank_t kept = 0;
  for (rank_t d = 0; d < Rank; ++d) {
    if (d != dimension) {
      extents[kept] = view.extent(d);
      strides.strides[kept] = view.layout().stride(d);
      ++kept;
    }
  }
  // The extents are a subset of valid extents, and the remaining dimensions
  // of a layout that passes the uniqueness test pass it.
  const Result<Extents<Rank - 1>> made =
      MakeExtents(std::span<const extent_t, Rank - 1>(extents));
  if (!made.ok()) {
    return made.status();
  }
  const Result<Layout<Rank - 1>> layout = MakeLayout(*made, strides);
  if (!layout.ok()) {
    return layout.status();
  }
  if (layout->required_span() == 0) {
    // No elements (another extent is 0): no offset is formed, since the
    // product below need not fit for a layout without elements.
    return internal_view_operations::Over(view, 0, *layout);
  }
  // The slice has elements, so `view` has: `index` is then a coordinate
  // inside it, and the product is part of an offset of its layout and fits.
  return internal_view_operations::Over(
      view, index * view.layout().stride(dimension), *layout);
}

/**
 * @brief The rank-reducing slice of a read-only view, as Slice() of an
 *   ArrayView.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions, at least 2.
 * @param[in] view The view.
 * @param[in] dimension The dimension to fix.
 * @param[in] index The coordinate at which it is fixed.
 * @return The read-only slice; the failures of Slice().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
  requires(Rank >= 2)
[[nodiscard]] Result<ReadOnlyArrayView<T, Rank - 1>> Slice(
    const ReadOnlyArrayView<T, Rank>& view, rank_t dimension,
    index_t index) noexcept {
  return internal_view_operations::ReadOnly(
      view, [=](const ArrayView<T, Rank>& writable) {
        return Slice(writable, dimension, index);
      });
}

/**
 * @brief The view of `view` with its dimensions reordered: dimension `d` of
 *   the result is dimension `order[d]` of `view`, so the element
 *   @f$(i_0, \ldots, i_{R-1})@f$ of the result is the element of `view`
 *   whose coordinate in dimension `order[d]` is @f$i_d@f$.
 *
 * The result views the same memory in the same space; a permutation of a
 * rank-2 view by {1, 0} is its transpose.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @param[in] order A permutation of 0 to `Rank - 1`.
 * @return The permuted view; ErrorCode::kInvalidArgument when `order` is
 *   not a permutation of the dimensions.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<ArrayView<T, Rank>> Permute(
    const ArrayView<T, Rank>& view,
    std::type_identity_t<const std::array<rank_t, Rank>&> order) noexcept {
  std::array<bool, Rank> used{};
  std::array<extent_t, Rank> extents{};
  LayoutStride<Rank> strides{};
  for (rank_t d = 0; d < Rank; ++d) {
    if (order[d] >= Rank || used[order[d]]) {
      return Status(ErrorCode::kInvalidArgument,
                    "a permutation must name each dimension once");
    }
    used[order[d]] = true;
    extents[d] = view.extent(order[d]);
    strides.strides[d] = view.layout().stride(order[d]);
  }
  // Reordering valid extents and the strides of a layout that passes the
  // uniqueness test (which sorts by stride) keeps both valid.
  const Result<Extents<Rank>> made =
      MakeExtents(std::span<const extent_t, Rank>(extents));
  if (!made.ok()) {
    return made.status();
  }
  const Result<Layout<Rank>> layout = MakeLayout(*made, strides);
  if (!layout.ok()) {
    return layout.status();
  }
  return internal_view_operations::Over(view, 0, *layout);
}

/**
 * @brief The permutation of a read-only view, as Permute() of an ArrayView.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @param[in] order A permutation of 0 to `Rank - 1`.
 * @return The read-only permuted view; the failures of Permute().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<ReadOnlyArrayView<T, Rank>> Permute(
    const ReadOnlyArrayView<T, Rank>& view,
    std::type_identity_t<const std::array<rank_t, Rank>&> order) noexcept {
  return internal_view_operations::ReadOnly(
      view, [&order](const ArrayView<T, Rank>& writable) {
        return Permute(writable, order);
      });
}

namespace internal_view_operations {

/**
 * @brief Reshape() for either order of numbering.
 * @tparam Kind LayoutLeft or LayoutRight.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`.
 * @tparam NewRank Number of dimensions of the result.
 * @param[in] view The view.
 * @param[in] extents The new extents.
 * @return As Reshape().
 * @ingroup imce_foundation
 */
template <class Kind, BufferElement T, rank_t Rank, rank_t NewRank>
[[nodiscard]] Result<ArrayView<T, NewRank>> Reshape(
    const ArrayView<T, Rank>& view, const Extents<NewRank>& extents) noexcept {
  if (extents.size() != view.size()) {
    return Status(ErrorCode::kShape,
                  "a reshape needs as many elements as the view has");
  }
  const Result<Layout<Rank>> contiguous = MakeLayout(view.extents(), Kind{});
  if (!contiguous.ok() || !view.layout().SameMapping(*contiguous)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a reshape needs a view laid out contiguously in the "
                  "order of the reshape");
  }
  const Result<Layout<NewRank>> layout = MakeLayout(extents, Kind{});
  if (!layout.ok()) {
    return layout.status();
  }
  return Over(view, 0, *layout);
}

}  // namespace internal_view_operations

/**
 * @brief The view of the elements of `view` with other extents, keeping
 *   the numbering of the elements with the first index fastest: element
 *   number @f$k@f$ of `view` (ArrayView::AtLinear()) is element number
 *   @f$k@f$ of the result.
 *
 * `view` must map its coordinates as the left layout of its extents does
 * (strides of dimensions of extent 1 are free), so its elements are
 * contiguous in that order; the result has the left layout of `extents`
 * over the same memory in the same space.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`.
 * @tparam NewRank Number of dimensions of the result.
 * @param[in] view The view.
 * @param[in] extents The new extents.
 * @param[in] kind Selects the numbering with the first index fastest.
 * @return The reshaped view; ErrorCode::kShape when `extents` has another
 *   number of elements; ErrorCode::kInvalidArgument when `view` is not
 *   laid out as the left layout of its extents.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank, rank_t NewRank>
[[nodiscard]] Result<ArrayView<T, NewRank>> Reshape(
    const ArrayView<T, Rank>& view, const Extents<NewRank>& extents,
    LayoutLeft kind = {}) noexcept {
  static_cast<void>(kind);
  return internal_view_operations::Reshape<LayoutLeft>(view, extents);
}

/**
 * @brief The view of the elements of `view` with other extents, keeping
 *   the numbering of the elements with the last index fastest.
 *
 * `view` must map its coordinates as the right layout of its extents does
 * (strides of dimensions of extent 1 are free); the result has the right
 * layout of `extents` over the same memory in the same space.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`.
 * @tparam NewRank Number of dimensions of the result.
 * @param[in] view The view.
 * @param[in] extents The new extents.
 * @param[in] kind Selects the numbering with the last index fastest.
 * @return The reshaped view; ErrorCode::kShape when `extents` has another
 *   number of elements; ErrorCode::kInvalidArgument when `view` is not
 *   laid out as the right layout of its extents.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank, rank_t NewRank>
[[nodiscard]] Result<ArrayView<T, NewRank>> Reshape(
    const ArrayView<T, Rank>& view, const Extents<NewRank>& extents,
    LayoutRight kind) noexcept {
  static_cast<void>(kind);
  return internal_view_operations::Reshape<LayoutRight>(view, extents);
}

/**
 * @brief The reshape of a read-only view in the order of `Kind`, as
 *   Reshape() of an ArrayView.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions of `view`.
 * @tparam NewRank Number of dimensions of the result.
 * @tparam Kind LayoutLeft (the default) or LayoutRight.
 * @param[in] view The view.
 * @param[in] extents The new extents.
 * @param[in] kind The order of the numbering.
 * @return The read-only reshaped view; the failures of Reshape().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank, rank_t NewRank, class Kind = LayoutLeft>
  requires std::same_as<Kind, LayoutLeft> || std::same_as<Kind, LayoutRight>
[[nodiscard]] Result<ReadOnlyArrayView<T, NewRank>> Reshape(
    const ReadOnlyArrayView<T, Rank>& view, const Extents<NewRank>& extents,
    Kind kind = {}) noexcept {
  return internal_view_operations::ReadOnly(
      view, [&extents, kind](const ArrayView<T, Rank>& writable) {
        return Reshape(writable, extents, kind);
      });
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_SCALARS_VIEW_OPERATIONS_H_
