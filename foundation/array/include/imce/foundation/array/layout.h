// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/dense/layout.h
/**
 * @file
 * @brief Layout<Rank>: how the coordinates of an array map to element
 *   offsets (left, right or given strides).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_LAYOUT_H_
#define IMCE_FOUNDATION_ARRAY_LAYOUT_H_

#include <array>
#include <cstdint>
#include <span>

#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"

namespace imce {

/**
 * @brief How a Layout was made.
 * @ingroup imce_foundation
 */
enum class LayoutKind : std::uint8_t {
  kLeft,    ///< The first index varies fastest (column-major).
  kRight,   ///< The last index varies fastest (row-major).
  kStride,  ///< Strides given by the caller.
};

/**
 * @brief Selects the left layout: the first index varies fastest.
 * @ingroup imce_foundation
 */
struct LayoutLeft {};

/**
 * @brief Selects the right layout: the last index varies fastest.
 * @ingroup imce_foundation
 */
struct LayoutRight {};

/**
 * @brief Selects a layout with the given strides, in elements.
 * @tparam Rank Number of dimensions.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
struct LayoutStride {
  std::array<stride_t, Rank> strides;  ///< One stride per dimension.
};

template <rank_t Rank>
class Layout;

namespace internal_layout {

template <rank_t Rank>
Result<Layout<Rank>> Make(const Extents<Rank>& extents,
                          const std::array<stride_t, Rank>& strides,
                          LayoutKind kind) noexcept;

}  // namespace internal_layout

/**
 * @brief Maps the coordinates of a `Rank`-dimensional array to element
 *   offsets: the offset of @f$(i_0, \ldots, i_{R-1})@f$ is
 *   @f$\sum_d i_d s_d@f$ for the strides @f$s_d \ge 0@f$.
 *
 * Every layout MakeLayout() makes passes a sufficient uniqueness test
 * (Unique(), private), so it is unique: no two coordinates inside the
 * extents share an offset, so work on distinct coordinates never writes
 * one element twice. Its required span, one more than the largest offset
 * (0 when there are no elements), fits index_t. Trivially copyable; the
 * accessors marked IMCE_HOST_DEVICE are callable on the device.
 * @tparam Rank Number of dimensions, at least 1.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
class Layout {
 public:
  /**
   * @brief A layout of zero extents, every stride 0, with no elements
   *   (LayoutKind::kLeft).
   * @ingroup imce_foundation
   */
  Layout() noexcept = default;

  /**
   * @brief The extents.
   * @return The extents given to MakeLayout().
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const Extents<Rank>& extents() const noexcept {
    return extents_;
  }
  /**
   * @brief The stride of dimension `d`, in elements.
   * @param[in] d The dimension.
   * @return At least 0.
   * @pre `d < Rank`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE stride_t stride(rank_t d) const noexcept {
    return strides_[d];
  }
  /**
   * @brief The number of elements.
   * @return `extents().size()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t size() const noexcept {
    return extents_.size();
  }
  /**
   * @brief One more than the largest offset; 0 when there are no elements.
   * @return The number of elements of memory the layout reaches.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE index_t required_span() const noexcept {
    return span_;
  }
  /**
   * @brief How the layout was made.
   * @return The kind.
   * @ingroup imce_foundation
   */
  [[nodiscard]] LayoutKind kind() const noexcept { return kind_; }
  /**
   * @brief Whether the layout reaches every element of its span.
   * @return `required_span() == size()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool exhaustive() const noexcept {
    return span_ == extents_.size();
  }

  /**
   * @brief Whether both layouts map every coordinate to the same offset.
   * @param[in] other A layout of the same rank.
   * @return `true` when the extents are equal and either there are no
   *   elements (no stride is used) or every stride of a dimension whose
   *   extent exceeds 1 is equal (the stride of another dimension is never
   *   used).
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE bool SameMapping(
      const Layout& other) const noexcept {
    if (!(extents_ == other.extents_)) {
      return false;
    }
    if (extents_.size() == 0) {
      return true;
    }
    for (rank_t d = 0; d < Rank; ++d) {
      if (extents_.extent(d) > 1 && strides_[d] != other.strides_[d]) {
        return false;
      }
    }
    return true;
  }

  /**
   * @brief The offset of a coordinate.
   * @param[in] coordinates One coordinate per dimension.
   * @return The offset; ErrorCode::kIndex when a coordinate is outside
   *   [0, extent).
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<index_t> Offset(
      std::span<const index_t, Rank> coordinates) const noexcept {
    for (rank_t d = 0; d < Rank; ++d) {
      if (coordinates[d] < 0 || coordinates[d] >= extents_.extent(d)) {
        return Status(ErrorCode::kIndex, "a coordinate is outside its extent");
      }
    }
    // Inside the extents the offset is at most required_span() - 1.
    index_t offset = 0;
    for (rank_t d = 0; d < Rank; ++d) {
      offset += coordinates[d] * strides_[d];
    }
    return offset;
  }

  /**
   * @brief The offset of the coordinate numbered `linear` when the
   *   coordinates are numbered with the first index fastest, whatever the
   *   layout: the order in which element-wise work visits them.
   * @param[in] linear The number, in [0, size()).
   * @return The offset.
   * @pre `0 <= linear < size()`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE index_t
  OffsetOfLinear(index_t linear) const noexcept {
    index_t offset = 0;
    for (rank_t d = 0; d < Rank; ++d) {
      const extent_t n = extents_.extent(d);
      offset += (linear % n) * strides_[d];
      linear /= n;
    }
    return offset;
  }

 private:
  template <rank_t R>
  friend Result<Layout<R>> internal_layout::Make(
      const Extents<R>& extents, const std::array<stride_t, R>& strides,
      LayoutKind kind) noexcept;

  /**
   * @brief The uniqueness test of MakeLayout(), a sufficient one: ordered by
   *   stride, the dimensions of extent above 1 each have a stride larger
   *   than the largest offset the dimensions before them reach.
   *
   * Left and right layouts pass it; a layout that fails it is refused even
   * when it happens to be unique (such as extents {3, 2} with strides
   * {2, 3}, offsets 0, 2, 4, 3, 5, 7).
   * @param[in] extents The extents.
   * @param[in] strides The strides, each at least 0, whose span fits.
   * @return Whether the test passes.
   * @ingroup imce_foundation
   */
  [[nodiscard]] static bool Unique(
      const Extents<Rank>& extents,
      const std::array<stride_t, Rank>& strides) noexcept {
    if (extents.size() == 0) {
      return true;  // no coordinates, so nothing to tell apart
    }
    std::array<rank_t, Rank> order{};
    rank_t active = 0;
    for (rank_t d = 0; d < Rank; ++d) {
      if (extents.extent(d) > 1) {
        order[active++] = d;
      }
    }
    // Insertion sort by stride; one dimension needs none (and g++ at -O3
    // cannot see that the loop below is then empty).
    if constexpr (Rank > 1) {
      for (rank_t i = 1; i < active; ++i) {
        const rank_t value = order[i];
        rank_t j = i;
        while (j > 0 && strides[value] < strides[order[j - 1]]) {
          order[j] = order[j - 1];
          --j;
        }
        order[j] = value;
      }
    }
    // The span is known to fit, so no sum below overflows.
    index_t reached = 0;  // largest offset reached so far
    for (rank_t i = 0; i < active; ++i) {
      const rank_t d = order[i];
      if (strides[d] <= reached) {
        return false;
      }
      reached += (extents.extent(d) - 1) * strides[d];
    }
    return true;
  }

  Extents<Rank> extents_;
  stride_t strides_[Rank] = {};
  index_t span_ = 0;
  LayoutKind kind_ = LayoutKind::kLeft;
};

namespace internal_layout {

/**
 * @brief Makes the layout of `extents` with `strides` (each at least 0),
 *   checking its span and uniqueness.
 * @tparam Rank Number of dimensions.
 * @param[in] extents The extents.
 * @param[in] strides The strides.
 * @param[in] kind How the strides were chosen.
 * @return The layout; ErrorCode::kOverflow when the span does not fit;
 *   ErrorCode::kInvalidArgument when the layout is not unique.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
Result<Layout<Rank>> Make(const Extents<Rank>& extents,
                          const std::array<stride_t, Rank>& strides,
                          LayoutKind kind) noexcept {
  Layout<Rank> made;
  made.extents_ = extents;
  made.kind_ = kind;
  for (rank_t d = 0; d < Rank; ++d) {
    made.strides_[d] = strides[d];
  }
  if (extents.size() == 0) {
    made.span_ = 0;
    return made;
  }
  index_t largest = 0;
  for (rank_t d = 0; d < Rank; ++d) {
    const Result<index_t> term =
        CheckedMultiply<index_t>(extents.extent(d) - 1, strides[d]);
    if (!term.ok()) {
      return Status(ErrorCode::kOverflow, "a layout offset overflows");
    }
    const Result<index_t> next = CheckedAdd<index_t>(largest, *term);
    if (!next.ok()) {
      return Status(ErrorCode::kOverflow, "a layout offset overflows");
    }
    largest = *next;
  }
  const Result<index_t> span = CheckedAdd<index_t>(largest, 1);
  if (!span.ok()) {
    return Status(ErrorCode::kOverflow, "a layout span overflows");
  }
  made.span_ = *span;
  if (!Layout<Rank>::Unique(extents, strides)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a layout fails the uniqueness test: it may map two "
                  "coordinates to the same element");
  }
  return made;
}

}  // namespace internal_layout

/**
 * @brief The left layout of `extents`: @f$s_0 = 1@f$,
 *   @f$s_{d+1} = s_d n_d@f$.
 * @tparam Rank Number of dimensions.
 * @param[in] extents The extents.
 * @return The layout; ErrorCode::kOverflow when a stride or the span does
 *   not fit.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] Result<Layout<Rank>> MakeLayout(
    const Extents<Rank>& extents, LayoutLeft /*kind*/ = {}) noexcept {
  std::array<stride_t, Rank> strides{};
  stride_t stride = 1;
  for (rank_t d = 0; d < Rank; ++d) {
    strides[d] = stride;
    const Result<stride_t> next =
        CheckedMultiply<stride_t>(stride, extents.extent(d));
    if (!next.ok()) {
      return Status(ErrorCode::kOverflow, "a left-layout stride overflows");
    }
    stride = *next;
  }
  return internal_layout::Make<Rank>(extents, strides, LayoutKind::kLeft);
}

/**
 * @brief The right layout of `extents`: @f$s_{R-1} = 1@f$,
 *   @f$s_{d-1} = s_d n_d@f$.
 * @tparam Rank Number of dimensions.
 * @param[in] extents The extents.
 * @return As MakeLayout(const Extents&, LayoutLeft).
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] Result<Layout<Rank>> MakeLayout(const Extents<Rank>& extents,
                                              LayoutRight /*kind*/) noexcept {
  std::array<stride_t, Rank> strides{};
  stride_t stride = 1;
  for (rank_t reverse = Rank; reverse > 0; --reverse) {
    const rank_t d = reverse - 1;
    strides[d] = stride;
    const Result<stride_t> next =
        CheckedMultiply<stride_t>(stride, extents.extent(d));
    if (!next.ok()) {
      return Status(ErrorCode::kOverflow, "a right-layout stride overflows");
    }
    stride = *next;
  }
  return internal_layout::Make<Rank>(extents, strides, LayoutKind::kRight);
}

/**
 * @brief The layout of `extents` with the given strides.
 * @tparam Rank Number of dimensions.
 * @param[in] extents The extents.
 * @param[in] layout The strides, in elements.
 * @return The layout; ErrorCode::kInvalidArgument when a stride is
 *   negative or the layout fails the sufficient uniqueness test (ordered by
 *   stride, each dimension of extent above 1 must have a stride larger than
 *   the largest offset the dimensions before it reach), which every layout
 *   with two coordinates sharing an offset fails and some unique layouts
 *   fail too (extents {3, 2} with strides {2, 3});
 *   ErrorCode::kOverflow when the span does not fit.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] Result<Layout<Rank>> MakeLayout(
    const Extents<Rank>& extents, const LayoutStride<Rank>& layout) noexcept {
  for (const stride_t stride : layout.strides) {
    if (stride < 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "a layout stride must not be negative");
    }
  }
  return internal_layout::Make<Rank>(extents, layout.strides,
                                     LayoutKind::kStride);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_LAYOUT_H_
