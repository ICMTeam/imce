// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Host and device memory: measured amounts, kept apart from
 *   estimates.
 *
 * A ByteAmount says whether its bytes were measured or estimated, and an
 * amount derived from an estimate stays an estimate, so a report can never
 * present an estimate as a measurement (docs/mathematics/error-and-cost.md
 * section 5, "measured cost"). The measurements are:
 *
 * - PeakHostMemory(): the largest resident set of the process so far
 *   (getrusage, ru_maxrss), as the operating system counts it;
 * - CurrentHostMemory(): the resident set now (/proc/self/statm);
 * - MeasureDeviceMemory(): total, free and used memory of the device the
 *   runtime uses (cudaMemGetInfo). The used memory is that of the whole
 *   device, other processes included, and comprises what the CUDA runtime
 *   reserves (contexts, the runtime's allocation pool), so the device
 *   allocation of some work is measured as the difference of two
 *   measurements around it.
 *
 * Host measurements read Linux interfaces; elsewhere they report
 * kUnsupported.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_RESOURCES_H_
#define IMCE_FOUNDATION_METERING_RESOURCES_H_

#include <cstdint>

#include "imce/foundation/core/result.h"

namespace imce {

/**
 * @brief Whether an amount was measured or estimated.
 * @ingroup imce_foundation
 */
enum class AmountSource : std::uint8_t {
  kMeasured,   ///< Read from the operating system or the device.
  kEstimated,  ///< Predicted, for example by a work model.
};

/**
 * @brief A number of bytes and whether it was measured or estimated.
 * @ingroup imce_foundation
 */
class ByteAmount {
 public:
  /**
   * @brief A measured amount.
   * @param[in] bytes The bytes.
   * @return The amount, marked measured.
   * @ingroup imce_foundation
   */
  [[nodiscard]] static constexpr ByteAmount Measured(
      std::uint64_t bytes) noexcept {
    return {bytes, AmountSource::kMeasured};
  }

  /**
   * @brief An estimated amount.
   * @param[in] bytes The bytes.
   * @return The amount, marked estimated.
   * @ingroup imce_foundation
   */
  [[nodiscard]] static constexpr ByteAmount Estimated(
      std::uint64_t bytes) noexcept {
    return {bytes, AmountSource::kEstimated};
  }

  /**
   * @brief The bytes.
   * @return The number of bytes.
   * @ingroup imce_foundation
   */
  [[nodiscard]] constexpr std::uint64_t bytes() const noexcept {
    return bytes_;
  }

  /**
   * @brief Whether the amount was measured or estimated.
   * @return The source.
   * @ingroup imce_foundation
   */
  [[nodiscard]] constexpr AmountSource source() const noexcept {
    return source_;
  }

  /**
   * @brief Whether the amount was measured.
   * @return True for a measured amount.
   * @ingroup imce_foundation
   */
  [[nodiscard]] constexpr bool measured() const noexcept {
    return source_ == AmountSource::kMeasured;
  }

 private:
  constexpr ByteAmount(std::uint64_t bytes, AmountSource source) noexcept
      : bytes_(bytes), source_(source) {}

  std::uint64_t bytes_;
  AmountSource source_;
};

/**
 * @brief The sum of two amounts; measured only when both are.
 * @param[in] a An amount.
 * @param[in] b An amount.
 * @return The sum, or kOverflow when it passes @f$2^{64} - 1@f$.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ByteAmount> AddBytes(ByteAmount a, ByteAmount b) noexcept;

/**
 * @brief The difference `a - b` of two amounts, for example of two
 *   measurements around some work; measured only when both are.
 * @param[in] a The larger amount.
 * @param[in] b The amount subtracted.
 * @return The difference, or kOverflow when `b` exceeds `a`.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ByteAmount> SubtractBytes(ByteAmount a,
                                               ByteAmount b) noexcept;

/**
 * @brief The largest resident set of this process so far.
 * @return The bytes, measured; kIo (provider "system", native code the
 *   errno) if it cannot be read; kOverflow if the bytes pass
 *   @f$2^{64} - 1@f$; kUnsupported off Linux.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ByteAmount> PeakHostMemory() noexcept;

/**
 * @brief The resident set of this process now.
 * @return The bytes, measured; kIo if /proc/self/statm cannot be read or
 *   parsed; kOverflow if the bytes pass @f$2^{64} - 1@f$; kUnsupported
 *   off Linux.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ByteAmount> CurrentHostMemory() noexcept;

/**
 * @brief Memory of the device the runtime uses, measured at one moment.
 * @ingroup imce_foundation
 */
struct DeviceMemory {
  /// The memory of the device.
  ByteAmount total = ByteAmount::Measured(0);
  /// The memory not in use by any process.
  ByteAmount free = ByteAmount::Measured(0);
  /// total - free: in use by any process, the CUDA runtime included.
  ByteAmount used = ByteAmount::Measured(0);
};

/**
 * @brief Measures the memory of the device the runtime uses.
 * @return The amounts, all measured; otherwise the status of
 *   CurrentDevice() when it fails (kUnavailable when the build has no
 *   device support or no device is present, kProvider or kAllocation for
 *   an error of the CUDA runtime), or kProvider (provider `cuda`) or
 *   kAllocation for an error of the CUDA runtime while measuring.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DeviceMemory> MeasureDeviceMemory() noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_RESOURCES_H_
