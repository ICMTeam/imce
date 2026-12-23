// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Index ranges of rank 1 to 3 for ParallelFor and ParallelReduce
 *   over an ExecutionContext (execution model 2).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_EXEC2_RANGE_H_
#define IMCE_FOUNDATION_RUNTIME_EXEC2_RANGE_H_

#include <limits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"

namespace imce {

/**
 * @brief The ranks a Range may have: 1, 2 or 3.
 * @tparam Rank The candidate rank.
 * @ingroup imce_foundation
 */
template <int Rank>
concept RangeRank = Rank >= 1 && Rank <= 3;

/**
 * @brief A multi-index of `Rank` components, callable on the host and the
 *   device.
 * @tparam Rank 1, 2 or 3.
 * @ingroup imce_foundation
 */
template <int Rank>
  requires RangeRank<Rank>
struct MultiIndex {
  /** @brief The components, dimension 0 first. */
  index_t values[Rank];  // NOLINT(modernize-avoid-c-arrays)

  /**
   * @brief Component `dimension`.
   * @param[in] dimension In [0, Rank).
   * @return The component.
   */
  IMCE_HOST_DEVICE constexpr index_t& operator[](int dimension) noexcept {
    return values[dimension];
  }
  /**
   * @brief Component `dimension`.
   * @param[in] dimension In [0, Rank).
   * @return The component.
   */
  IMCE_HOST_DEVICE constexpr const index_t& operator[](
      int dimension) const noexcept {
    return values[dimension];
  }
};

/**
 * @brief The box @f$[l_0, u_0) \times \dots \times [l_{R-1}, u_{R-1})@f$ of
 *   multi-indices.
 *
 * Positions number the indices of the box in row-major order (the last
 * dimension varies fastest), from 0 to Size() - 1, relative to the lower
 * corner; ArgMinReducer and ArgMaxReducer report positions, which Unravel()
 * turns back into multi-indices. A range is a value; ParallelFor and
 * ParallelReduce check it with Size() before they use it.
 * @tparam Rank 1, 2 or 3.
 * @ingroup imce_foundation
 */
template <int Rank>
  requires RangeRank<Rank>
class Range {
 public:
  /**
   * @brief The box from `lower` (included) to `upper` (excluded).
   * @param[in] lower The lower corner.
   * @param[in] upper The upper corner.
   */
  constexpr Range(MultiIndex<Rank> lower, MultiIndex<Rank> upper) noexcept
      : lower_(lower), upper_(upper) {}
  /**
   * @brief The range [0, n0).
   * @param[in] n0 Extent of dimension 0.
   */
  explicit constexpr Range(index_t n0) noexcept
    requires(Rank == 1)
      : lower_{{0}}, upper_{{n0}} {}
  /**
   * @brief The range [0, n0) x [0, n1).
   * @param[in] n0 Extent of dimension 0.
   * @param[in] n1 Extent of dimension 1.
   */
  constexpr Range(index_t n0, index_t n1) noexcept
    requires(Rank == 2)
      : lower_{{0, 0}}, upper_{{n0, n1}} {}
  /**
   * @brief The range [0, n0) x [0, n1) x [0, n2).
   * @param[in] n0 Extent of dimension 0.
   * @param[in] n1 Extent of dimension 1.
   * @param[in] n2 Extent of dimension 2.
   */
  constexpr Range(index_t n0, index_t n1, index_t n2) noexcept
    requires(Rank == 3)
      : lower_{{0, 0, 0}}, upper_{{n0, n1, n2}} {}

  /**
   * @brief The lower corner (included).
   * @return The corner.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr MultiIndex<Rank> lower()
      const noexcept {
    return lower_;
  }
  /**
   * @brief The upper corner (excluded).
   * @return The corner.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr MultiIndex<Rank> upper()
      const noexcept {
    return upper_;
  }

  /**
   * @brief The number of multi-indices in the box.
   * @return The product of the extents @f$u_d - l_d@f$, 0 when one of
   *   them is 0 (whatever the others are); ErrorCode::kInvalidArgument when
   *   an upper bound is below its lower bound; ErrorCode::kOverflow when an
   *   extent, or the product of extents none of which is 0, is not
   *   representable in index_t.
   */
  [[nodiscard]] Result<index_t> Size() const noexcept {
    // Every extent is checked first, so that an empty box is empty whatever
    // its other extents are.
    bool empty = false;
    for (int d = 0; d < Rank; ++d) {
      if (upper_[d] < lower_[d]) {
        return Status(ErrorCode::kInvalidArgument,
                      "a range's upper bound is below its lower bound");
      }
      // upper - lower overflows only when lower is negative.
      if (lower_[d] < 0 &&
          upper_[d] > std::numeric_limits<index_t>::max() + lower_[d]) {
        return Status(ErrorCode::kOverflow,
                      "a range's extent is not representable in index_t");
      }
      empty = empty || upper_[d] == lower_[d];
    }
    if (empty) {
      return index_t{0};
    }
    index_t size = 1;
    for (int d = 0; d < Rank; ++d) {
      const Result<index_t> product =
          CheckedMultiply(size, upper_[d] - lower_[d]);
      if (!product.ok()) {
        return product.status();
      }
      size = *product;
    }
    return size;
  }

  /**
   * @brief The multi-index at a row-major position.
   * @param[in] position In [0, Size()), for a range whose Size() is OK.
   * @return The multi-index, lower corner included.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr MultiIndex<Rank> Unravel(
      index_t position) const noexcept {
    MultiIndex<Rank> index{};
    for (int d = Rank - 1; d > 0; --d) {
      const index_t extent = upper_[d] - lower_[d];
      index[d] = lower_[d] + (position % extent);
      position /= extent;
    }
    index[0] = lower_[0] + position;
    return index;
  }

 private:
  MultiIndex<Rank> lower_;
  MultiIndex<Rank> upper_;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_EXEC2_RANGE_H_
