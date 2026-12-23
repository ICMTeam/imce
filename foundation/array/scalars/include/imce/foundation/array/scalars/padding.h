// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Padding maps: wrap, edge, reflect and symmetric folding of a
 *   coordinate outside an extent back inside it, and PaddedView, which
 *   reads a view at any coordinates through them.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_SCALARS_PADDING_H_
#define IMCE_FOUNDATION_ARRAY_SCALARS_PADDING_H_

#include <array>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"

namespace imce {

/**
 * @brief How a coordinate outside [0, n) is mapped inside, as the modes of
 *   the same names of `numpy.pad`. For n = 3 the coordinates -3 to 5 map
 *   to: kWrap 0 1 2 | 0 1 2 | 0 1 2; kEdge 0 0 0 | 0 1 2 | 2 2 2;
 *   kReflect 1 2 1 | 0 1 2 | 1 0 1; kSymmetric 2 1 0 | 0 1 2 | 2 1 0.
 * @ingroup imce_foundation
 */
enum class Padding : std::uint8_t {
  kWrap,       ///< Periodic: @f$i \bmod n@f$.
  kEdge,       ///< The nearest end: @f$\min(\max(i, 0), n - 1)@f$.
  kReflect,    ///< Mirrored about the end elements, which are not
               ///< repeated: period @f$2(n - 1)@f$ (0 when n = 1).
  kSymmetric,  ///< Mirrored about the ends, the end elements repeated:
               ///< period @f$2n@f$.
};

/**
 * @brief The number of Padding enumerators.
 * @ingroup imce_foundation
 */
inline constexpr int kPaddingCount = 4;

/**
 * @brief The coordinate inside [0, n) that `padding` maps `i` to; a
 *   coordinate inside is its own image. Exact for every index_t `i` (no
 *   intermediate overflows).
 * @param[in] padding The padding, one of the enumerators.
 * @param[in] i The coordinate, any value.
 * @param[in] n The extent, at least 1.
 * @return The coordinate in [0, n).
 * @pre `n >= 1` and `padding` is an enumerator; not checked (PadIndex()
 *   checks them).
 * @ingroup imce_foundation
 */
[[nodiscard]] IMCE_HOST_DEVICE constexpr index_t FoldIndex(
    Padding padding, index_t i, extent_t n) noexcept {
  if (padding == Padding::kEdge) {
    if (i < 0) {
      return 0;
    }
    return i >= n ? n - 1 : i;
  }
  // Floor division of i by the period of one copy, m: i = q m + r with
  // 0 <= r < m; the copy number q says whether the copy is mirrored.
  const index_t m = padding == Padding::kReflect ? n - 1 : n;
  if (m == 0) {
    return 0;  // kReflect with n = 1: every coordinate is the one element
  }
  index_t q = i / m;
  index_t r = i % m;
  if (r < 0) {
    r += m;
    --q;
  }
  const bool mirrored = q % 2 != 0;
  switch (padding) {
    case Padding::kWrap:
      return r;
    case Padding::kReflect:
      return mirrored ? m - r : r;
    default:  // kSymmetric
      return mirrored ? n - 1 - r : r;
  }
}

/**
 * @brief Checked FoldIndex() for host code.
 * @param[in] padding The padding.
 * @param[in] i The coordinate, any value.
 * @param[in] n The extent.
 * @return The coordinate in [0, n); ErrorCode::kShape when `n < 1` (no
 *   element to map to); ErrorCode::kInvalidArgument when `padding` is not
 *   an enumerator.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<index_t> PadIndex(Padding padding, index_t i,
                                              extent_t n) noexcept {
  if (static_cast<int>(padding) >= kPaddingCount) {
    return Status(ErrorCode::kInvalidArgument, "an unknown padding");
  }
  if (n < 1) {
    return Status(ErrorCode::kShape, "padding needs at least one element");
  }
  return FoldIndex(padding, i, n);
}

/**
 * @brief Reads a view at any coordinates, mapping each coordinate inside
 *   its extent with the padding of its dimension: the infinite padded
 *   array of `numpy.pad` without storing it.
 *
 * Made by MakePaddedView(); it holds a ReadOnlyArrayView, so it never
 * writes, and like it is a shallow copy, callable on the host and the
 * device (operator()).
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
class PaddedView {
 public:
  /**
   * @brief The element the coordinates map to.
   * @tparam Indices Integer types, one per dimension.
   * @param[in] indices The coordinates, any values representable in
   *   index_t (each is converted to index_t first).
   * @return A `const` reference to the element at
   *   `FoldIndex(padding(d), indices[d], extent(d))` per dimension.
   * @pre Each coordinate is representable in index_t (an unsigned value
   *   above its largest would wrap); on the host, the view is in host
   *   memory (checked in debug builds by ArrayView).
   * @ingroup imce_foundation
   */
  template <std::integral... Indices>
    requires(sizeof...(Indices) == Rank)
  IMCE_HOST_DEVICE const T& operator()(Indices... indices) const noexcept {
    return At(std::make_integer_sequence<rank_t, Rank>{},
              static_cast<index_t>(indices)...);
  }

  /**
   * @brief The padded view.
   * @return The view.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const ReadOnlyArrayView<T, Rank>& view()
      const noexcept {
    return view_;
  }
  /**
   * @brief The padding of dimension `d`.
   * @param[in] d The dimension.
   * @return The padding.
   * @pre `d < Rank`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE Padding padding(rank_t d) const noexcept {
    return paddings_[d];
  }

 private:
  template <BufferElement U, rank_t R>
  friend Result<PaddedView<U, R>> MakePaddedView(
      const ReadOnlyArrayView<U, R>& view,
      std::type_identity_t<const std::array<Padding, R>&> paddings) noexcept;

  // Only MakePaddedView() makes one: a padded view always has elements.
  PaddedView() noexcept = default;

  template <rank_t... Dims, class... Index>
  [[nodiscard]] IMCE_HOST_DEVICE const T& At(
      std::integer_sequence<rank_t, Dims...> /*d*/,
      Index... indices) const noexcept {
    return view_(FoldIndex(paddings_[Dims], indices, view_.extent(Dims))...);
  }

  ReadOnlyArrayView<T, Rank> view_;
  // A C array, not std::array, so that device code can read it.
  Padding paddings_[Rank] = {};
};

/**
 * @brief Reads `view` through the padding of each dimension.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view; a writable view converts.
 * @param[in] paddings The padding of each dimension.
 * @return The padded view; ErrorCode::kShape when `view` has no elements
 *   (no coordinate has an image); ErrorCode::kInvalidArgument when a
 *   padding is not an enumerator.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<PaddedView<T, Rank>> MakePaddedView(
    const ReadOnlyArrayView<T, Rank>& view,
    std::type_identity_t<const std::array<Padding, Rank>&> paddings) noexcept {
  for (const Padding padding : paddings) {
    if (static_cast<int>(padding) >= kPaddingCount) {
      return Status(ErrorCode::kInvalidArgument, "an unknown padding");
    }
  }
  if (view.size() == 0) {
    return Status(ErrorCode::kShape, "padding needs at least one element");
  }
  PaddedView<T, Rank> made;
  made.view_ = view;
  for (rank_t d = 0; d < Rank; ++d) {
    made.paddings_[d] = paddings[d];
  }
  return made;
}

/**
 * @brief MakePaddedView() of a writable view, read through its read-only
 *   view.
 * @tparam T Element type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @param[in] paddings The padding of each dimension.
 * @return As MakePaddedView(const ReadOnlyArrayView&, ...).
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
[[nodiscard]] Result<PaddedView<T, Rank>> MakePaddedView(
    const ArrayView<T, Rank>& view,
    std::type_identity_t<const std::array<Padding, Rank>&> paddings) noexcept {
  return MakePaddedView(AsReadOnly(view), paddings);
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_SCALARS_PADDING_H_
