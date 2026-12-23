// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief ReadOnlyArrayView<T, Rank>: borrowed access to an array that
 *   cannot write its elements.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_SCALARS_READ_ONLY_VIEW_H_
#define IMCE_FOUNDATION_ARRAY_SCALARS_READ_ONLY_VIEW_H_

#include <concepts>
#include <span>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

template <BufferElement T, rank_t Rank>
class ReadOnlyArrayView;

namespace internal_read_only_view {

/**
 * @brief The writable view a read-only view was made from, for the
 *   operations of foundation.array that only read through it.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The read-only view.
 * @return The underlying view.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] IMCE_HOST_DEVICE const ArrayView<T, Rank>& Underlying(
    const ReadOnlyArrayView<T, Rank>& view) noexcept {
  return view.view_;
}

}  // namespace internal_read_only_view

/**
 * @brief Borrowed access to the elements of a `Rank`-dimensional array of
 *   `T` in one memory space that can only read them.
 *
 * Made from an ArrayView (implicitly, so every function taking a read-only
 * view accepts a writable one) and never converted back: its accessors
 * give `const T&` and `const T*`, and the operations of foundation.array
 * that write (Fill, Transform, Assign) do not accept it. Like ArrayView it
 * does not own or extend the lifetime of the memory, copies are shallow,
 * operator() and AtLinear() are callable on the host and on the device,
 * and At() is the checked host access. Reading does not make the elements
 * constant: a writable view of the same memory may still change them.
 * @tparam T Element type, a BufferElement (not `const`-qualified).
 * @tparam Rank Number of dimensions, at least 1.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
class ReadOnlyArrayView {
 public:
  /**
   * @brief An empty host view (zero extents).
   * @ingroup imce_foundation
   */
  ReadOnlyArrayView() noexcept = default;

  /**
   * @brief Reads the elements `view` reaches.
   * @param[in] view The writable view.
   * @ingroup imce_foundation
   */
  // Every writable view may be read: the conversion is the point.
  // NOLINTNEXTLINE(google-explicit-constructor)
  IMCE_HOST_DEVICE ReadOnlyArrayView(const ArrayView<T, Rank>& view) noexcept
      : view_(view) {}

  /**
   * @brief The element at the given coordinates, read-only; the checks of
   *   ArrayView::operator() apply (a debug build aborts on the host for
   *   device memory or a coordinate outside its extent).
   * @tparam Indices Integer types convertible to index_t, one per dimension.
   * @param[in] indices The coordinates.
   * @return A `const` reference to the element.
   * @pre `0 <= indices[d] < extent(d)`; on the host, space() is
   *   MemorySpace::kHost.
   * @ingroup imce_foundation
   */
  template <std::integral... Indices>
    requires(sizeof...(Indices) == Rank)
  IMCE_HOST_DEVICE const T& operator()(Indices... indices) const noexcept {
    return view_(indices...);
  }

  /**
   * @brief The element numbered `linear` with the first index fastest
   *   (ArrayView::AtLinear()), read-only.
   * @param[in] linear The number, in [0, size()).
   * @return A `const` reference to the element.
   * @pre `0 <= linear < size()`; on the host, space() is MemorySpace::kHost.
   *   Not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const T& AtLinear(
      index_t linear) const noexcept {
    return view_.AtLinear(linear);
  }

  /**
   * @brief Checked host access to the element at `coordinates`, as
   *   ArrayView::At().
   * @param[in] coordinates One coordinate per dimension.
   * @return A pointer to the `const` element; ErrorCode::kMemoryAccess when
   *   the view is not in host memory, ErrorCode::kIndex when a coordinate
   *   is outside its extent.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<const T*> At(
      std::span<const index_t, Rank> coordinates) const noexcept {
    const Result<T*> element = view_.At(coordinates);
    if (!element.ok()) {
      return element.status();
    }
    return static_cast<const T*>(*element);
  }

  /**
   * @brief The element at offset 0.
   * @return A pointer to `const`; null when the view has no elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const T* data() const noexcept {
    return view_.data();
  }
  /**
   * @brief The layout.
   * @return The layout.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const Layout<Rank>& layout() const noexcept {
    return view_.layout();
  }
  /**
   * @brief The extents.
   * @return `layout().extents()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const Extents<Rank>& extents() const noexcept {
    return view_.extents();
  }
  /**
   * @brief The extent of dimension `d`.
   * @param[in] d The dimension.
   * @return The extent.
   * @pre `d < Rank`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t extent(rank_t d) const noexcept {
    return view_.extent(d);
  }
  /**
   * @brief The number of elements.
   * @return At least 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t size() const noexcept {
    return view_.size();
  }
  /**
   * @brief Where the elements live.
   * @return The space of the memory.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE MemorySpace space() const noexcept {
    return view_.space();
  }

 private:
  template <BufferElement U, rank_t R>
  friend IMCE_HOST_DEVICE const ArrayView<U, R>&
  internal_read_only_view::Underlying(
      const ReadOnlyArrayView<U, R>& view) noexcept;

  ArrayView<T, Rank> view_;
};

/**
 * @brief The read-only view of `view`.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The writable view.
 * @return The view, reading the same elements.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] IMCE_HOST_DEVICE ReadOnlyArrayView<T, Rank> AsReadOnly(
    const ArrayView<T, Rank>& view) noexcept {
  return ReadOnlyArrayView<T, Rank>(view);
}

/**
 * @brief The part of a read-only view, as Subview() of an ArrayView.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @param[in] offsets The first coordinate of the part, per dimension.
 * @param[in] extents The extents of the part.
 * @return The read-only subview; ErrorCode::kIndex when an offset is
 *   negative or the part reaches beyond an extent of `view`.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<ReadOnlyArrayView<T, Rank>> Subview(
    const ReadOnlyArrayView<T, Rank>& view,
    std::type_identity_t<std::span<const index_t, Rank>> offsets,
    const Extents<Rank>& extents) noexcept {
  Result<ArrayView<T, Rank>> part =
      Subview(internal_read_only_view::Underlying(view), offsets, extents);
  if (!part.ok()) {
    return part.status();
  }
  return ReadOnlyArrayView<T, Rank>(*part);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_SCALARS_READ_ONLY_VIEW_H_
