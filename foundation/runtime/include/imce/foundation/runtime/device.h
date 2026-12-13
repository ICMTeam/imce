// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The CUDA device: whether it is available, what it is, and waiting
 *   for its work (Fence).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_DEVICE_H_
#define IMCE_FOUNDATION_RUNTIME_DEVICE_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief Whether this build supports the device and one is present.
 *
 * True when the CUDA device count query succeeds with a positive count.
 * False in a CPU-only build (IMCE_RUNTIME_CUDA off) and, in a CUDA build,
 * when the query reports no device (cudaErrorNoDevice or a count of 0), a
 * driver too old (cudaErrorInsufficientDriver) or only the driver stub
 * library (cudaErrorStubLibrary). In these cases, and only these, the
 * device calls report ErrorCode::kUnavailable for an absent device
 * (device work requested from a translation unit not compiled by the
 * device compiler is refused with it too; see parallel.h).
 *
 * Also false when the query observes another error of the CUDA runtime,
 * for example one left by failed device work. Such an error is taken by
 * the query: one the device recovers from is not reported again, and a
 * later call may succeed; one that leaves the CUDA context unusable is
 * reported by the later calls that observe it (see Fence()), as
 * ErrorCode::kProvider, or ErrorCode::kAllocation for a CUDA allocation
 * error. The runtime uses device 0; more devices are not supported.
 * @return Whether the query succeeded with a positive count.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool DeviceAvailable() noexcept;

/**
 * @brief Description of the device the runtime uses.
 * @ingroup imce_foundation
 */
class DeviceInfo {
 public:
  /**
   * @brief An empty description: no name, capability 0.0, no memory.
   * @ingroup imce_foundation
   */
  DeviceInfo() noexcept = default;
  /**
   * @brief Describes a device.
   * @param[in] name The name; at most 255 characters are kept.
   * @param[in] major Major compute capability.
   * @param[in] minor Minor compute capability.
   * @param[in] total_memory Total device memory in bytes.
   * @ingroup imce_foundation
   */
  DeviceInfo(std::string_view name, int major, int minor,
             std::int64_t total_memory) noexcept
      : major_(major), minor_(minor), total_memory_(total_memory) {
    const std::size_t count =
        name.size() < name_.size() - 1 ? name.size() : name_.size() - 1;
    name.copy(name_.data(), count);
  }

  /**
   * @brief The device name reported by the driver.
   * @return A view valid while this DeviceInfo is alive and not assigned to.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::string_view name() const noexcept {
    return {name_.data()};
  }
  /**
   * @brief Major compute capability.
   * @return For example 8 for an sm_86 device.
   * @ingroup imce_foundation
   */
  [[nodiscard]] int major() const noexcept { return major_; }
  /**
   * @brief Minor compute capability.
   * @return For example 6 for an sm_86 device.
   * @ingroup imce_foundation
   */
  [[nodiscard]] int minor() const noexcept { return minor_; }
  /**
   * @brief Total device memory in bytes.
   * @return The amount the driver reports.
   * @ingroup imce_foundation
   */
  [[nodiscard]] std::int64_t total_memory() const noexcept {
    return total_memory_;
  }

 private:
  std::array<char, 256> name_{};
  int major_ = 0;
  int minor_ = 0;
  std::int64_t total_memory_ = 0;
};

/**
 * @brief Describes the device the runtime uses.
 * @return The description; ErrorCode::kUnavailable when there is no
 *   device; for an error the CUDA runtime reports, ErrorCode::kProvider
 *   (provider `cuda`, native code the CUDA error), or
 *   ErrorCode::kAllocation when that error is a CUDA allocation error.
 * @note Thread-safe; does not throw.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DeviceInfo> CurrentDevice() noexcept;

/**
 * @brief For the device, waits until all device work of the process has
 *   completed and reports an error of that work, as the CUDA runtime
 *   reports it (with several failures, which one is unspecified); for the
 *   host, returns at once.
 *
 * Host work completes before the ParallelFor that runs it returns, on the
 * thread that called it; a host Fence does not wait for host work on other
 * threads, with which the caller synchronises by its own means before
 * using that work's output. A device ParallelFor may return before its work
 * completes; Fence is where an error of that work is reported (ADR 0012 item
 * 4). An error the device recovers from (an allocation failure, say) is
 * reported once, by the call that observes it. An error that leaves the CUDA
 * context unusable (an illegal address in device work, say) stays: later calls
 * that observe it report it again, as Fence does. A call that does not
 * reach a CUDA operation which observes it (one refused for its
 * arguments, a release of memory) does not report it.
 * @param[in] space The space to wait for.
 * @return OK; ErrorCode::kUnavailable for the device when there is none;
 *   for an error of the device work or of the CUDA runtime,
 *   ErrorCode::kProvider (provider `cuda`, native code the CUDA error), or
 *   ErrorCode::kAllocation when that error is a CUDA allocation error.
 * @note Thread-safe; does not throw.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status Fence(MemorySpace space) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_DEVICE_H_
