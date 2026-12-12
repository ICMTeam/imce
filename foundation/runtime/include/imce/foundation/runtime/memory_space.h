// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The memory spaces of the runtime: host and device.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_MEMORY_SPACE_H_
#define IMCE_FOUNDATION_RUNTIME_MEMORY_SPACE_H_

#include <cstdint>
#include <string_view>

namespace imce {

/**
 * @brief Where memory lives and where work executes.
 *
 * Data move between spaces only through Copy(); there is no implicit copy
 * and no managed memory (ADR 0012 item 4).
 * @ingroup imce_foundation
 */
enum class MemorySpace : std::uint8_t {
  kHost,    ///< Host memory; work runs on the calling thread.
  kDevice,  ///< Memory of the CUDA device; work runs on the device.
};

/**
 * @brief The number of memory spaces, the enumerators of MemorySpace.
 * @ingroup imce_foundation
 */
inline constexpr int kMemorySpaceCount = 2;

/**
 * @brief The name of a memory space, as research/interfaces/runtime.json
 *   lists it.
 * @param[in] space The space.
 * @return `"host"` or `"device"`; `"unknown"` for a value outside the
 *   enumeration. A view of a string literal.
 * @note Thread-safe; does not allocate.
 * @ingroup imce_foundation
 */
[[nodiscard]] constexpr std::string_view MemorySpaceName(
    MemorySpace space) noexcept {
  switch (space) {
    case MemorySpace::kHost:
      return "host";
    case MemorySpace::kDevice:
      return "device";
  }
  return "unknown";
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_MEMORY_SPACE_H_
