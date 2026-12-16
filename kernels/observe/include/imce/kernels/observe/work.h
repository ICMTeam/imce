// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The work of the observation operators of kernels.observe, as raw
 *   counts.
 * Every cost counts (R10): each function of kernels.observe adds to an
 * ObserveWork the values it read and wrote and the call itself. A call
 * that is refused (a status other than OK and kNumerical) reads no value
 * and charges nothing; one that ends with kNumerical charges the values it
 * read and one failed call. A call checks before it starts that its counts
 * have room, so a count never wraps.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OBSERVE_WORK_H_
#define IMCE_KERNELS_OBSERVE_WORK_H_

#include <cstddef>
#include <cstdint>
#include <limits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/types.h"

namespace imce {

/**
 * @brief Raw counts of the work of the observation operators.
 * @note Not thread-safe: one ObserveWork is updated by one thread at a
 *   time.
 * @ingroup imce_kernels
 */
struct ObserveWork {
  /// Values read: accepted-level values by SampleLinear(), operand values
  /// by the norms and integrals.
  std::uint64_t values_read = 0;
  /// Values written: the samples of SampleLinear().
  std::uint64_t samples = 0;
  /// Calls that completed.
  std::uint64_t calls = 0;
  /// Calls that ended with ErrorCode::kNumerical.
  std::uint64_t failed_calls = 0;
};

namespace internal_kernels_observe_work {

/**
 * @brief The bytes a view's layout spans, from its first element.
 * @tparam Rank The view's rank.
 * @param[in] view The view.
 * @return Its required span times the size of a double.
 */
template <rank_t Rank>
[[nodiscard]] std::size_t SpanBytes(
    const ArrayView<double, Rank>& view) noexcept {
  return static_cast<std::size_t>(view.elements().size()) * sizeof(double);
}

/**
 * @brief Whether two ranges of bytes intersect.
 * @param[in] a The first byte of one range.
 * @param[in] a_bytes Its length in bytes.
 * @param[in] b The first byte of the other range.
 * @param[in] b_bytes Its length in bytes.
 * @return Whether both are non-empty and intersect.
 */
[[nodiscard]] inline bool IntersectBytes(const void* a, std::size_t a_bytes,
                                         const void* b,
                                         std::size_t b_bytes) noexcept {
  if (a_bytes == 0 || b_bytes == 0 || a == nullptr || b == nullptr) {
    return false;
  }
  // Compared as integers: the ranges may belong to different objects.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  return a_begin < b_begin + b_bytes && b_begin < a_begin + a_bytes;
}

/**
 * @brief Whether an output view shares memory with another view.
 * @tparam Rank The other view's rank.
 * @param[in] out The output vector.
 * @param[in] other The other view.
 * @return Whether their spans intersect.
 */
template <rank_t Rank>
[[nodiscard]] bool Shares(const ArrayView<double, 1>& out,
                          const ArrayView<double, Rank>& other) noexcept {
  return IntersectBytes(out.data(), SpanBytes(out), other.data(),
                        SpanBytes(other));
}

/**
 * @brief Whether counts of `read`, `written` and one more call fit in
 *   `work`.
 * @param[in] work The counts.
 * @param[in] read Values to be read.
 * @param[in] written Values to be written.
 * @return Whether every count has room.
 */
[[nodiscard]] inline bool HasRoom(const ObserveWork& work, std::uint64_t read,
                                  std::uint64_t written) noexcept {
  constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
  return read <= kMax - work.values_read && written <= kMax - work.samples &&
         work.calls < kMax && work.failed_calls < kMax;
}

/**
 * @brief Charges a call that ended with kNumerical after reading `read`
 *   values (room checked on entry).
 * @param[in] read Values read.
 * @param[in,out] work The counts.
 */
inline void ChargeFailure(std::uint64_t read, ObserveWork& work) noexcept {
  work.values_read += read;
  ++work.failed_calls;
}

}  // namespace internal_kernels_observe_work

}  // namespace imce

#endif  // IMCE_KERNELS_OBSERVE_WORK_H_
