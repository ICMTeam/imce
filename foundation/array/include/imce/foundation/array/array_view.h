// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/dense/view.h
/**
 * @file
 * @brief ArrayView<T, Rank>: borrowed access to a multi-dimensional array
 *   in one memory space.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_ARRAY_VIEW_H_
#define IMCE_FOUNDATION_ARRAY_ARRAY_VIEW_H_

#include <array>
#include <concepts>
#include <span>
#include <type_traits>

#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief Borrowed access to the elements of a `Rank`-dimensional array of
 *   `T` in one memory space, through a Layout.
 *
 * Like View, it does not own its memory or extend its lifetime, and copies
 * are shallow. Its layout is unique (Layout), so element-wise work never
 * writes one element twice. operator() is callable on the host and on the
 * device; At() is the checked host access. Made by MakeArrayView() and
 * Subview(). elements() gives the View of the
 * memory the layout reaches, which is what ParallelFor lists.
 * @tparam T Element type, a BufferElement.
 * @tparam Rank Number of dimensions, at least 1.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
class ArrayView {
 public:
  /**
   * @brief An empty host view (zero extents).
   * @ingroup imce_foundation
   */
  ArrayView() noexcept = default;

  /**
   * @brief The element at the given coordinates.
   *
   * On the host, a debug build aborts through imce::AssertionFailure() when
   * the view is in device memory (an implicit host access to device
   * memory) or a coordinate is outside its extent. A release build and
   * device code do not check.
   * @tparam Indices Integer types convertible to index_t, one per dimension.
   * @param[in] indices The coordinates.
   * @return A reference to the element, valid while the viewed memory is.
   * @pre `0 <= indices[d] < extent(d)`; on the host, space() is
   *   MemorySpace::kHost.
   * @ingroup imce_foundation
   */
  template <std::integral... Indices>
    requires(sizeof...(Indices) == Rank)
  IMCE_HOST_DEVICE T& operator()(Indices... indices) const noexcept {
    const index_t coordinates[Rank] = {static_cast<index_t>(indices)...};
#ifndef __CUDA_ARCH__
    IMCE_DEBUG_ASSERT_MESSAGE(space_ == MemorySpace::kHost,
                              "host access to device memory");
    // Every coordinate is checked before any offset is computed: outside
    // the extents (for instance in a layout without elements) a product of
    // a coordinate and a stride may not fit.
    for (rank_t d = 0; d < Rank; ++d) {
      IMCE_DEBUG_ASSERT_MESSAGE(
          coordinates[d] >= 0 && coordinates[d] < layout_.extents().extent(d),
          "a coordinate is outside its extent");
    }
#endif
    index_t offset = 0;
    for (rank_t d = 0; d < Rank; ++d) {
      offset += coordinates[d] * layout_.stride(d);
    }
    return data_[offset];
  }

  /**
   * @brief The element numbered `linear` when the coordinates are numbered
   *   with the first index fastest (Layout::OffsetOfLinear()).
   * @param[in] linear The number, in [0, size()).
   * @return A reference to the element.
   * @pre `0 <= linear < size()`; on the host, space() is MemorySpace::kHost.
   *   Not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T& AtLinear(index_t linear) const noexcept {
    return data_[layout_.OffsetOfLinear(linear)];
  }

  /**
   * @brief Checked host access to the element at `coordinates`.
   * @param[in] coordinates One coordinate per dimension.
   * @return A pointer to the element; ErrorCode::kMemoryAccess when the view
   *   is not in host memory, ErrorCode::kIndex when a coordinate is outside
   *   its extent.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<T*> At(
      std::span<const index_t, Rank> coordinates) const noexcept {
    if (space_ != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess,
                    "host access to device memory; copy it to the host");
    }
    const Result<index_t> offset = layout_.Offset(coordinates);
    if (!offset.ok()) {
      return offset.status();
    }
    return data_ + *offset;
  }

  /**
   * @brief The memory the layout reaches, as a View in the view's space:
   *   what ParallelFor lists for work that uses this view.
   * @return `required_span()` elements from data().
   * @ingroup imce_foundation
   */
  [[nodiscard]] View<T> elements() const noexcept {
    return View<T>(data_, layout_.required_span(), space_);
  }

  /**
   * @brief The element at offset 0.
   * @return The pointer; null when the view has no elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T* data() const noexcept { return data_; }
  /**
   * @brief The layout.
   * @return The layout.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const Layout<Rank>& layout() const noexcept {
    return layout_;
  }
  /**
   * @brief The extents.
   * @return `layout().extents()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const Extents<Rank>& extents() const noexcept {
    return layout_.extents();
  }
  /**
   * @brief The extent of dimension `d`.
   * @param[in] d The dimension.
   * @return The extent.
   * @pre `d < Rank`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t extent(rank_t d) const noexcept {
    return layout_.extents().extent(d);
  }
  /**
   * @brief The number of elements.
   * @return At least 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t size() const noexcept {
    return layout_.size();
  }
  /**
   * @brief Where the elements live.
   * @return The space of the memory the view was made from.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE MemorySpace space() const noexcept {
    return space_;
  }

 private:
  template <BufferElement U, rank_t R>
  friend Result<ArrayView<U, R>> MakeArrayView(
      const View<U>& memory, const Layout<R>& layout) noexcept;

  ArrayView(T* data, const Layout<Rank>& layout, MemorySpace space) noexcept
      : data_(data), layout_(layout), space_(space) {}

  T* data_ = nullptr;
  Layout<Rank> layout_;
  MemorySpace space_ = MemorySpace::kHost;
};

/**
 * @brief Views the elements of `memory` through `layout`.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] memory The memory, in its space; it must hold at least
 *   `layout.required_span()` elements.
 * @param[in] layout How coordinates map to elements of `memory`.
 * @return The view, in the space of `memory`; ErrorCode::kShape when
 *   `memory` is shorter than the layout's span.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<ArrayView<T, Rank>> MakeArrayView(
    const View<T>& memory, const Layout<Rank>& layout) noexcept {
  if (memory.size() < layout.required_span()) {
    return Status(ErrorCode::kShape,
                  "the memory is shorter than the span of the layout");
  }
  return ArrayView<T, Rank>(
      layout.required_span() == 0 ? nullptr : memory.data(), layout,
      memory.space());
}

/**
 * @brief The part of `view` starting at `offsets` with `extents`, in the
 *   same space and with the same strides.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @param[in] offsets The first coordinate of the part, per dimension.
 * @param[in] extents The extents of the part.
 * @return The subview; ErrorCode::kIndex when an offset is negative or the
 *   part reaches beyond an extent of `view`.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<ArrayView<T, Rank>> Subview(
    const ArrayView<T, Rank>& view,
    std::type_identity_t<std::span<const index_t, Rank>> offsets,
    const Extents<Rank>& extents) noexcept {
  LayoutStride<Rank> strides{};
  for (rank_t d = 0; d < Rank; ++d) {
    if (offsets[d] < 0 || offsets[d] > view.extent(d) ||
        extents.extent(d) > view.extent(d) - offsets[d]) {
      return Status(ErrorCode::kIndex,
                    "a subview reaches beyond the extents of its view");
    }
    strides.strides[d] = view.layout().stride(d);
  }
  Result<Layout<Rank>> layout = MakeLayout(extents, strides);
  if (!layout.ok()) {
    // A part of a unique layout is unique and spans no more than it.
    return layout.status();
  }
  if (extents.size() == 0) {
    return MakeArrayView(View<T>(nullptr, 0, view.space()), *layout);
  }
  // Every offset is then a coordinate inside `view`, so the sum is an
  // offset of its layout and fits.
  index_t start = 0;
  for (rank_t d = 0; d < Rank; ++d) {
    start += offsets[d] * view.layout().stride(d);
  }
  return MakeArrayView(
      View<T>(view.data() + start, layout->required_span(), view.space()),
      *layout);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_ARRAY_VIEW_H_
