// SPDX-License-Identifier: Apache-2.0
// The host side of the runtime: allocation, copies, completion and the
// device queries. With IMCE_RUNTIME_CUDA it calls the CUDA runtime API (a C
// interface, compiled by the host compiler); without it every device
// request returns ErrorCode::kUnavailable.
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <new>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

#ifdef IMCE_RUNTIME_CUDA
#include <cuda_runtime_api.h>
#include <driver_types.h>

#include <cstdint>
#endif

namespace imce {
namespace {

Status NoDevice() noexcept {
  return Status(ErrorCode::kUnavailable,
                "no device: this build has no CUDA support or no device is "
                "present");
}

#ifdef IMCE_RUNTIME_CUDA
Status CudaStatus(cudaError_t error) noexcept {
  if (error == cudaSuccess) {
    return Status::Ok();
  }
  const ErrorCode code = error == cudaErrorMemoryAllocation
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, cudaGetErrorString(error), "cuda",
                static_cast<std::int64_t>(error));
}
#endif

}  // namespace

bool DeviceAvailable() noexcept {
#ifdef IMCE_RUNTIME_CUDA
  int count = 0;
  return cudaGetDeviceCount(&count) == cudaSuccess && count > 0;
#else
  return false;
#endif
}

Result<DeviceInfo> CurrentDevice() noexcept {
  if (!DeviceAvailable()) {
    return NoDevice();
  }
#ifdef IMCE_RUNTIME_CUDA
  cudaDeviceProp properties{};
  Status status = CudaStatus(cudaGetDeviceProperties(&properties, 0));
  if (!status.ok()) {
    return status;
  }
  const std::string_view name(
      properties.name, strnlen(properties.name, sizeof(properties.name)));
  return DeviceInfo(name, properties.major, properties.minor,
                    static_cast<std::int64_t>(properties.totalGlobalMem));
#else
  return NoDevice();
#endif
}

Status Fence(MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return Status::Ok();
  }
  if (!DeviceAvailable()) {
    return NoDevice();
  }
#ifdef IMCE_RUNTIME_CUDA
  return CudaStatus(cudaDeviceSynchronize());
#else
  return NoDevice();
#endif
}

namespace detail {

Result<void*> AllocateBytes(MemorySpace space, std::size_t bytes) noexcept {
  if (space == MemorySpace::kHost) {
    if (bytes == 0) {
      return static_cast<void*>(nullptr);
    }
    void* memory = ::operator new(bytes, std::nothrow);
    if (memory == nullptr) {
      return Status(ErrorCode::kAllocation, "host memory is exhausted");
    }
    std::memset(memory, 0, bytes);
    return memory;
  }
  if (!DeviceAvailable()) {
    return NoDevice();
  }
#ifdef IMCE_RUNTIME_CUDA
  if (bytes == 0) {
    return static_cast<void*>(nullptr);
  }
  void* memory = nullptr;
  Status status = CudaStatus(cudaMalloc(&memory, bytes));
  if (!status.ok()) {
    return status;
  }
  status = CudaStatus(cudaMemset(memory, 0, bytes));
  if (status.ok()) {
    status = CudaStatus(cudaDeviceSynchronize());
  }
  if (!status.ok()) {
    static_cast<void>(cudaFree(memory));
    return status;
  }
  return memory;
#else
  return NoDevice();
#endif
}

void FreeBytes(MemorySpace space, void* data) noexcept {
  if (data == nullptr) {
    return;
  }
  if (space == MemorySpace::kHost) {
    ::operator delete(data);
    return;
  }
#ifdef IMCE_RUNTIME_CUDA
  static_cast<void>(cudaFree(data));
#endif
}

Status CopyBytes(void* destination, MemorySpace destination_space,
                 const void* source, MemorySpace source_space,
                 std::size_t bytes) noexcept {
  if (destination_space == MemorySpace::kHost &&
      source_space == MemorySpace::kHost) {
    if (bytes != 0) {
      std::memmove(destination, source, bytes);
    }
    return Status::Ok();
  }
  if (!DeviceAvailable()) {
    return NoDevice();
  }
#ifdef IMCE_RUNTIME_CUDA
  // Waits for work launched before the copy, copies, then waits for the
  // copy: a device-to-device cudaMemcpy may return before it completes.
  Status status = CudaStatus(cudaDeviceSynchronize());
  if (status.ok()) {
    status =
        CudaStatus(cudaMemcpy(destination, source, bytes, cudaMemcpyDefault));
  }
  if (status.ok()) {
    status = CudaStatus(cudaDeviceSynchronize());
  }
  return status;
#else
  return NoDevice();
#endif
}

Status CheckSpaces(MemorySpace space,
                   std::initializer_list<ViewSpace> views) noexcept {
  for (const ViewSpace& view : views) {
    if (view.space() != space) {
      return Status(ErrorCode::kMemoryAccess,
                    "a view is not in the space where the work executes");
    }
  }
  if (space == MemorySpace::kDevice && !DeviceAvailable()) {
    return NoDevice();
  }
  return Status::Ok();
}

Status LaunchStatus() noexcept {
#ifdef IMCE_RUNTIME_CUDA
  return CudaStatus(cudaGetLastError());
#else
  return Status::Ok();
#endif
}

}  // namespace detail
}  // namespace imce
