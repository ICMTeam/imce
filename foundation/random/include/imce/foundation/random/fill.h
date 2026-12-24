// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Fills of a rank-1 view from a Philox4x32 engine, on the host or
 *   the device.
 *
 * FillBits(engine, out) writes into `out(i)` the word the engine would
 * return after `i` calls (`engine.At(i)`), and FillUniform<T>(engine, out)
 * the value UniformUnit<T>() would return as the @f$(i + 1)@f$-th call on
 * a copy of the engine: for `float` the top 24 bits of word @f$i@f$ times
 * @f$2^{-24}@f$, for `double` the top 53 bits of the 64-bit word made of
 * words @f$2i@f$ (high half) and @f$2i + 1@f$ times @f$2^{-53}@f$. The
 * engine is not changed: a caller that continues the stream discards
 * @f$n@f$ (bits, `float`) or @f$2n@f$ (`double`) words.
 *
 * Each element is computed on its own from the counter (Philox4x32::At),
 * with integer operations and an exact conversion, through ParallelFor of
 * foundation.runtime in the space of `out`; the device therefore writes
 * the same bits as the host. A call refuses, writing nothing, what
 * ParallelFor refuses (on the device: ErrorCode::kUnavailable when there
 * is no device or the translation unit was not compiled by the device
 * compiler). On the device the fill may still run when the call returns:
 * Fence() waits for it.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RANDOM_FILL_H_
#define IMCE_FOUNDATION_RANDOM_FILL_H_

#include <concepts>
#include <cstdint>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/distributions.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief Writes the next words of `engine` into `out` (see the file).
 * @param[in] engine The engine (not changed).
 * @param[out] out The view, on the host or the device.
 * @return Accepted (on the device the work may still run), or the refusal
 *   of ParallelFor.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Launched FillBits(
    const Philox4x32& engine, const ArrayView<std::uint32_t, 1>& out) noexcept {
  return ParallelFor(out.space(), out.extent(0), {},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       out(i) = engine.At(static_cast<std::uint64_t>(i));
                     });
}

/**
 * @brief Writes the next uniforms of `engine` into `out` (see the file).
 * @tparam T A RandomReal.
 * @param[in] engine The engine (not changed).
 * @param[out] out The view, on the host or the device.
 * @return Accepted (on the device the work may still run), or the refusal
 *   of ParallelFor.
 * @ingroup imce_foundation
 */
template <RandomReal T>
[[nodiscard]] Launched FillUniform(const Philox4x32& engine,
                                   const ArrayView<T, 1>& out) noexcept {
  return ParallelFor(
      out.space(), out.extent(0), {}, [=] IMCE_HOST_DEVICE(index_t i) {
        const auto position = static_cast<std::uint64_t>(i);
        if constexpr (std::same_as<T, float>) {
          out(i) = static_cast<float>(engine.At(position) >> 8U) * 0x1p-24F;
        } else {
          const std::uint64_t high = engine.At(2 * position);
          const std::uint64_t word =
              (high << 32U) | engine.At((2 * position) + 1);
          out(i) = static_cast<double>(word >> 11U) * 0x1p-53;
        }
      });
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_RANDOM_FILL_H_
