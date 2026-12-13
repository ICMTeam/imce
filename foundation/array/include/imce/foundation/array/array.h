// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/dense/array.h
/**
 * @file
 * @brief Array<T, Rank>: an owning multi-dimensional array in one memory
 *   space, and Copy() of two arrays.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_ARRAY_H_
#define IMCE_FOUNDATION_ARRAY_ARRAY_H_

#include <memory>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

template <BufferElement T, rank_t Rank>
class Array;

namespace internal_array {

template <BufferElement T, rank_t Rank>
Result<Array<T, Rank>> Allocate(MemorySpace space,
                                Result<Layout<Rank>> layout) noexcept;

}  // namespace internal_array

template <BufferElement T, rank_t Rank>
[[nodiscard]] Status Copy(const Array<T, Rank>& source,
                          Array<T, Rank>& destination) noexcept;

/**
 * @brief Owns the elements of a `Rank`-dimensional array of `T` in one
 *   memory space, in a left or right layout.
 *
 * Made by CreateArray(). Move-only; the elements live in a Buffer, so they are
 * made zero, freed as Buffer frees them and moved between spaces only through
 * Copy(). Reached through view(), and from host code through HostView(), which
 * refuses device memory. Host only (the object itself; its view() is what
 * device code uses). Not synchronised.
 * @tparam T Element type, a BufferElement.
 * @tparam Rank Number of dimensions, at least 1.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
class Array {
 public:
  /**
   * @brief An empty host array (zero extents).
   * @ingroup imce_foundation
   */
  Array() noexcept = default;
  /**
   * @brief Not copyable: a copy between spaces is explicit (Copy()).
   * @ingroup imce_foundation
   */
  Array(const Array&) = delete;
  /**
   * @brief Not copyable: a copy between spaces is explicit (Copy()).
   * @return Never returns.
   * @ingroup imce_foundation
   */
  Array& operator=(const Array&) = delete;
  /**
   * @brief Takes over the elements of `other`, which is left an empty host
   *   array (zero extents).
   * @param[in,out] other The array to move from.
   * @ingroup imce_foundation
   */
  Array(Array&& other) noexcept
      : buffer_(std::move(other.buffer_)),
        layout_(std::exchange(other.layout_, Layout<Rank>())) {}
  /**
   * @brief Frees this array's elements and takes over those of `other`,
   *   which is left an empty host array; moving an array onto itself
   *   changes nothing.
   * @param[in,out] other The array to move from.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Array& operator=(Array&& other) noexcept {
    if (this != std::addressof(other)) {
      buffer_ = std::move(other.buffer_);
      layout_ = std::exchange(other.layout_, Layout<Rank>());
    }
    return *this;
  }
  /**
   * @brief Frees the elements as Buffer does.
   * @ingroup imce_foundation
   */
  ~Array() = default;

  /**
   * @brief A view of all elements, in the array's space.
   * @return The view, valid until this array is destroyed, moved from or
   *   assigned to.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ArrayView<T, Rank> view() const noexcept {
    // The buffer holds exactly the span of the layout.
    return *MakeArrayView(buffer_.view(), layout_);
  }

  /**
   * @brief A view of all elements for host code.
   * @return The view; ErrorCode::kMemoryAccess when the array is in device
   *   memory: host access to device memory goes through Copy().
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<ArrayView<T, Rank>> HostView() const noexcept {
    if (space() != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess,
                    "host access to a device array; copy it to the host");
    }
    return view();
  }

  /**
   * @brief The buffer holding the elements.
   * @return The buffer, of `layout().required_span()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Buffer<T>& buffer() const noexcept { return buffer_; }
  /**
   * @brief The layout.
   * @return The layout.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Layout<Rank>& layout() const noexcept { return layout_; }
  /**
   * @brief The extents.
   * @return The extents given to CreateArray().
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Extents<Rank>& extents() const noexcept {
    return layout_.extents();
  }
  /**
   * @brief The number of elements.
   * @return At least 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] extent_t size() const noexcept { return layout_.size(); }
  /**
   * @brief Where the elements live.
   * @return The space given to CreateArray().
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept { return buffer_.space(); }

 private:
  template <BufferElement U, rank_t R>
  friend Status Copy(const Array<U, R>& source,
                     Array<U, R>& destination) noexcept;
  template <BufferElement U, rank_t R>
  friend Result<Array<U, R>> internal_array::Allocate(
      MemorySpace space, Result<Layout<R>> layout) noexcept;

  Buffer<T> buffer_;
  Layout<Rank> layout_;
};

namespace internal_array {

/**
 * @brief Allocates an array of `layout` in `space`, every byte zero.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] space Where the elements live.
 * @param[in] layout The layout, or why it could not be made.
 * @return The array, or the failure of the layout or of CreateBuffer().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
Result<Array<T, Rank>> Allocate(MemorySpace space,
                                Result<Layout<Rank>> layout) noexcept {
  if (!layout.ok()) {
    return layout.status();
  }
  Result<Buffer<T>> buffer = CreateBuffer<T>(space, layout->required_span());
  if (!buffer.ok()) {
    return buffer.status();
  }
  Array<T, Rank> made;
  made.buffer_ = std::move(buffer).value();
  made.layout_ = *layout;
  return made;
}

}  // namespace internal_array

/**
 * @brief Allocates an array of `extents` in `space` in the left layout,
 *   every byte of its elements zero.
 *
 * Completes before it returns, as CreateBuffer().
 * @tparam T Element type, a BufferElement.
 * @tparam Rank Number of dimensions.
 * @param[in] space Where the elements live.
 * @param[in] extents The extents.
 * @param[in] kind LayoutLeft.
 * @return The array; the failures of MakeLayout() and of CreateBuffer()
 *   (ErrorCode::kOverflow when the byte count does not fit,
 *   ErrorCode::kAllocation, ErrorCode::kUnavailable for the device when
 *   there is none, ErrorCode::kProvider).
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<Array<T, Rank>> CreateArray(
    MemorySpace space, const Extents<Rank>& extents,
    LayoutLeft kind = {}) noexcept {
  return internal_array::Allocate<T, Rank>(space, MakeLayout(extents, kind));
}

/**
 * @brief Allocates an array of `extents` in `space` in the right layout.
 * @tparam T Element type, a BufferElement.
 * @tparam Rank Number of dimensions.
 * @param[in] space Where the elements live.
 * @param[in] extents The extents.
 * @param[in] kind LayoutRight.
 * @return As the left-layout CreateArray().
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<Array<T, Rank>> CreateArray(MemorySpace space,
                                                 const Extents<Rank>& extents,
                                                 LayoutRight kind) noexcept {
  return internal_array::Allocate<T, Rank>(space, MakeLayout(extents, kind));
}

/**
 * @brief Copies the elements of `source` into `destination`, between any
 *   two spaces, as imce::Copy() of their buffers does (it completes before
 *   it returns and waits as that copy does).
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] source The array to copy from.
 * @param[in,out] destination The array to copy into; its space, extents
 *   and layout are kept.
 * @return OK; ErrorCode::kShape when the extents differ;
 *   ErrorCode::kInvalidArgument when the extents agree but the layouts map
 *   coordinates to different offsets (a left and a right layout of more
 *   than one dimension of extent above 1); nothing is copied for either;
 *   otherwise the failures of imce::Copy() of two buffers.
 * @note Does not throw.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Status Copy(const Array<T, Rank>& source,
                          Array<T, Rank>& destination) noexcept {
  if (!(source.extents() == destination.extents())) {
    return Status(ErrorCode::kShape, "a copy needs arrays of equal extents");
  }
  if (!source.layout().SameMapping(destination.layout())) {
    return Status(ErrorCode::kInvalidArgument,
                  "a copy needs arrays of the same layout");
  }
  // Equal extents and mapping give equal spans, so the buffers have equal
  // sizes.
  return Copy(source.buffer(), destination.buffer_);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_ARRAY_H_
