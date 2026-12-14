// SPDX-License-Identifier: Apache-2.0
// Host memory from Linux (getrusage and /proc/self/statm); device memory
// from the CUDA runtime API (cudaMemGetInfo) in a build with
// IMCE_RUNTIME_CUDA, set by foundation.runtime for the layer library.
#include "imce/foundation/metering/resources.h"

#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <system_error>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/device.h"

#ifdef __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

#ifdef IMCE_RUNTIME_CUDA
#include <cuda_runtime_api.h>
#include <driver_types.h>

#include <cstddef>
#endif

namespace imce {
namespace internal_foundation_metering_resources {
namespace {

AmountSource Combined(ByteAmount a, ByteAmount b) noexcept {
  return a.measured() && b.measured() ? AmountSource::kMeasured
                                      : AmountSource::kEstimated;
}

ByteAmount Make(std::uint64_t bytes, AmountSource source) noexcept {
  return source == AmountSource::kMeasured ? ByteAmount::Measured(bytes)
                                           : ByteAmount::Estimated(bytes);
}

// `count` units of `unit` bytes, or kOverflow.
Result<std::uint64_t> Bytes(std::uint64_t count, std::uint64_t unit) noexcept {
  if (unit != 0 && count > std::numeric_limits<std::uint64_t>::max() / unit) {
    return Status(ErrorCode::kOverflow, "the memory size overflows");
  }
  return count * unit;
}

#ifdef IMCE_RUNTIME_CUDA
Status CudaStatus(cudaError_t error) noexcept {
  if (error == cudaSuccess) {
    return Status::Ok();
  }
  static_cast<void>(cudaGetLastError());
  const ErrorCode code = error == cudaErrorMemoryAllocation
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, cudaGetErrorString(error), "cuda",
                static_cast<std::int64_t>(error));
}
#endif

}  // namespace
}  // namespace internal_foundation_metering_resources

Result<ByteAmount> AddBytes(ByteAmount a, ByteAmount b) noexcept {
  if (b.bytes() > std::numeric_limits<std::uint64_t>::max() - a.bytes()) {
    return Status(ErrorCode::kOverflow, "the sum of the amounts overflows");
  }
  return internal_foundation_metering_resources::Make(
      a.bytes() + b.bytes(),
      internal_foundation_metering_resources::Combined(a, b));
}

Result<ByteAmount> SubtractBytes(ByteAmount a, ByteAmount b) noexcept {
  if (b.bytes() > a.bytes()) {
    return Status(ErrorCode::kOverflow,
                  "the amount subtracted is larger than the amount");
  }
  return internal_foundation_metering_resources::Make(
      a.bytes() - b.bytes(),
      internal_foundation_metering_resources::Combined(a, b));
}

Result<ByteAmount> PeakHostMemory() noexcept {
#ifdef __linux__
  // struct rusage comes from <sys/resource.h> through a private glibc
  // header.
  // NOLINTNEXTLINE(misc-include-cleaner)
  rusage usage{};
  errno = 0;
  if (getrusage(RUSAGE_SELF, &usage) != 0) {
    return Status(ErrorCode::kIo, "the resource usage cannot be read", "system",
                  static_cast<std::int64_t>(errno));
  }
  if (usage.ru_maxrss < 0) {
    return Status(ErrorCode::kIo, "the resource usage is negative");
  }
  // Linux reports ru_maxrss in kibibytes.
  const Result<std::uint64_t> bytes =
      internal_foundation_metering_resources::Bytes(
          static_cast<std::uint64_t>(usage.ru_maxrss), 1024U);
  if (!bytes.ok()) {
    return bytes.status();
  }
  return ByteAmount::Measured(*bytes);
#else
  return Status(ErrorCode::kUnsupported,
                "host memory is measured on Linux only");
#endif
}

Result<ByteAmount> CurrentHostMemory() noexcept {
#ifdef __linux__
  errno = 0;
  std::FILE* file = std::fopen("/proc/self/statm", "r");
  if (file == nullptr) {
    return Status(ErrorCode::kIo, "/proc/self/statm cannot be opened", "system",
                  static_cast<std::int64_t>(errno));
  }
  // The first two fields, decimal numbers of pages separated by a space:
  // the program size and the resident set. Anything else is refused.
  std::array<char, 256> line{};
  const bool read = std::fgets(line.data(), line.size(), file) != nullptr;
  static_cast<void>(std::fclose(file));
  if (!read) {
    return Status(ErrorCode::kIo, "/proc/self/statm cannot be read");
  }
  const char* const end = line.data() + std::strlen(line.data());
  std::uint64_t size = 0;
  std::uint64_t resident = 0;
  const std::from_chars_result first = std::from_chars(line.data(), end, size);
  if (first.ec != std::errc() || first.ptr == end || *first.ptr != ' ') {
    return Status(ErrorCode::kIo, "/proc/self/statm cannot be parsed");
  }
  const std::from_chars_result second =
      std::from_chars(first.ptr + 1, end, resident);
  if (second.ec != std::errc() || second.ptr == end ||
      (*second.ptr != ' ' && *second.ptr != '\n')) {
    return Status(ErrorCode::kIo, "/proc/self/statm cannot be parsed");
  }
  const std::int64_t page = sysconf(_SC_PAGESIZE);
  if (page <= 0) {
    return Status(ErrorCode::kIo, "the page size cannot be read");
  }
  const Result<std::uint64_t> bytes =
      internal_foundation_metering_resources::Bytes(
          resident, static_cast<std::uint64_t>(page));
  if (!bytes.ok()) {
    return bytes.status();
  }
  return ByteAmount::Measured(*bytes);
#else
  return Status(ErrorCode::kUnsupported,
                "host memory is measured on Linux only");
#endif
}

Result<DeviceMemory> MeasureDeviceMemory() noexcept {
  // The runtime's own refusal is passed on unchanged: kUnavailable without
  // a device, and a provider or allocation error of the CUDA runtime as
  // such, not as a missing device.
  const Result<DeviceInfo> device = CurrentDevice();
  if (!device.ok()) {
    return device.status();
  }
#ifdef IMCE_RUNTIME_CUDA
  std::size_t free = 0;
  std::size_t total = 0;
  const Status status = internal_foundation_metering_resources::CudaStatus(
      cudaMemGetInfo(&free, &total));
  if (!status.ok()) {
    return status;
  }
  DeviceMemory memory;
  memory.total = ByteAmount::Measured(static_cast<std::uint64_t>(total));
  memory.free = ByteAmount::Measured(static_cast<std::uint64_t>(free));
  memory.used = ByteAmount::Measured(
      static_cast<std::uint64_t>(total >= free ? total - free : 0));
  return memory;
#else
  return Status(ErrorCode::kUnavailable,
                "no device: this build has no CUDA support");
#endif
}

}  // namespace imce
