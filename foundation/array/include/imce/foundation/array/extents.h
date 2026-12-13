// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:include/asc/core/extents.h
/**
 * @file
 * @brief Extents<Rank>: the number of elements along each dimension of an
 *   array, validated when made.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_EXTENTS_H_
#define IMCE_FOUNDATION_ARRAY_EXTENTS_H_

#include <array>
#include <cstddef>
#include <limits>
#include <span>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"

namespace imce {

template <rank_t Rank>
class Extents;

namespace internal_extents {

template <rank_t Rank>
Result<Extents<Rank>> Make(const extent_t* extents) noexcept;

}  // namespace internal_extents

/**
 * @brief The extents of a `Rank`-dimensional array: one non-negative
 *   extent_t per dimension, whose product fits extent_t.
 *
 * Made by MakeExtents(), which refuses other values; a default-constructed
 * Extents has every extent 0. Trivially copyable, so device code receives it
 * by value; the accessors are callable on the host and on the device.
 * @tparam Rank Number of dimensions, at least 1.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
class Extents {
  static_assert(Rank >= 1, "an array has at least one dimension");

 public:
  /**
   * @brief Every extent 0.
   * @ingroup imce_foundation
   */
  Extents() noexcept = default;

  /**
   * @brief The number of dimensions.
   * @return `Rank`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE static constexpr rank_t rank() noexcept {
    return Rank;
  }

  /**
   * @brief The extent of dimension `d`.
   * @param[in] d The dimension.
   * @return The extent, at least 0.
   * @pre `d < Rank`; not checked.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t extent(rank_t d) const noexcept {
    return values_[d];
  }

  /**
   * @brief The number of elements, the product of the extents.
   * @return At least 0; 0 when an extent is 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE extent_t size() const noexcept {
    return size_;
  }

  /**
   * @brief Whether every extent equals that of `other`.
   * @param[in] other Extents of the same rank.
   * @return `true` when equal.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE bool operator==(
      const Extents& other) const noexcept {
    for (rank_t d = 0; d < Rank; ++d) {
      if (values_[d] != other.values_[d]) {
        return false;
      }
    }
    return true;
  }

 private:
  template <rank_t R>
  friend Result<Extents<R>> internal_extents::Make(
      const extent_t* extents) noexcept;

  // A C array, not std::array, so that device code can read it.
  extent_t values_[Rank] = {};
  extent_t size_ = 0;
};

namespace internal_extents {

/**
 * @brief Validates `Rank` extents.
 * @tparam Rank Number of dimensions.
 * @param[in] extents The first of `Rank` extents.
 * @return As MakeExtents().
 * @ingroup imce_foundation
 */
template <rank_t Rank>
Result<Extents<Rank>> Make(const extent_t* extents) noexcept {
  Extents<Rank> made;
  bool empty = false;
  for (rank_t d = 0; d < Rank; ++d) {
    if (extents[d] < 0) {
      return Status(ErrorCode::kShape, "an extent must not be negative");
    }
    empty = empty || extents[d] == 0;
    made.values_[d] = extents[d];
  }
  extent_t size = 1;
  for (rank_t d = 0; d < Rank; ++d) {
    const extent_t factor = extents[d] == 0 ? 1 : extents[d];
    const Result<extent_t> next = CheckedMultiply<extent_t>(size, factor);
    if (!next.ok()) {
      return Status(ErrorCode::kOverflow,
                    "the product of the extents does not fit extent_t");
    }
    size = *next;
  }
  made.size_ = empty ? 0 : size;
  return made;
}

}  // namespace internal_extents

/**
 * @brief Validates `extents`; the rank is the extent of the span.
 * @tparam N Number of dimensions, from 1 to the largest rank_t.
 * @param[in] extents One extent per dimension.
 * @return The extents; ErrorCode::kShape when an extent is negative,
 *   ErrorCode::kOverflow when the product of the nonzero extents does not
 *   fit extent_t (also when another extent is 0).
 * @ingroup imce_foundation
 */
template <std::size_t N>
  requires(N >= 1 && N != std::dynamic_extent &&
           N <= std::numeric_limits<rank_t>::max())
[[nodiscard]] Result<Extents<static_cast<rank_t>(N)>> MakeExtents(
    std::span<const extent_t, N> extents) noexcept {
  return internal_extents::Make<static_cast<rank_t>(N)>(extents.data());
}

/**
 * @brief Validates the extents given one per argument; the rank is their
 *   number.
 * @tparam Values Integer types (CheckedInteger), one per dimension.
 * @param[in] extents One extent per dimension, at least one.
 * @return As MakeExtents(std::span); ErrorCode::kOverflow also when a value
 *   does not fit extent_t.
 * @ingroup imce_foundation
 */
template <CheckedInteger... Values>
  requires(sizeof...(Values) >= 1)
[[nodiscard]] Result<Extents<sizeof...(Values)>> MakeExtents(
    Values... extents) noexcept {
  constexpr rank_t kRank = sizeof...(Values);
  const std::array<Result<extent_t>, kRank> cast = {
      CheckedCast<extent_t>(extents)...};
  std::array<extent_t, kRank> values{};
  for (rank_t d = 0; d < kRank; ++d) {
    if (!cast[d].ok()) {
      return cast[d].status();
    }
    values[d] = *cast[d];
  }
  return internal_extents::Make<kRank>(values.data());
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_EXTENTS_H_
