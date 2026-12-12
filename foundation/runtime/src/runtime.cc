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
#include <string_view>
#endif

namespace imce {
namespace {

Status NoDevice() noexcept {
  return Status(ErrorCode::kUnavailable,
                "no device: this build has no CUDA support or no device is "
                "present");
}

#ifdef IMCE_RUNTIME_CUDA
// The status of a CUDA runtime call that returned `error`. A failed call
// also leaves `error` as the runtime's last error; it is taken here, so
// that a later launch does not report it again.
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

#ifdef IMCE_RUNTIME_CUDA
// The stream on which device memory is allocated and zeroed: created once,
// non-blocking, so that waiting for it does not wait for the work on the
// default stream, where the runtime launches.
struct AllocationStream {
  cudaStream_t stream = nullptr;
  cudaError_t error = cudaSuccess;
};

const AllocationStream& TheAllocationStream() noexcept {
  static const AllocationStream kStream = [] {
    AllocationStream created;
    created.error =
        cudaStreamCreateWithFlags(&created.stream, cudaStreamNonBlocking);
    return created;
  }();
  return kStream;
}
#endif

// OK when device work can be requested; ErrorCode::kUnavailable when there
// is no device (no CUDA support, no driver or no device present); the CUDA
// error otherwise, for example one left by failed device work.
Status DeviceStatus() noexcept {
#ifdef IMCE_RUNTIME_CUDA
  int count = 0;
  const cudaError_t error = cudaGetDeviceCount(&count);
  if (error == cudaErrorNoDevice || error == cudaErrorInsufficientDriver) {
    static_cast<void>(cudaGetLastError());
    return NoDevice();
  }
  if (error != cudaSuccess) {
    return CudaStatus(error);
  }
  return count > 0 ? Status::Ok() : NoDevice();
#else
  return NoDevice();
#endif
}

}  // namespace

bool DeviceAvailable() noexcept { return DeviceStatus().ok(); }

Result<DeviceInfo> CurrentDevice() noexcept {
  Status status = DeviceStatus();
  if (!status.ok()) {
    return status;
  }
#ifdef IMCE_RUNTIME_CUDA
  cudaDeviceProp properties{};
  status = CudaStatus(cudaGetDeviceProperties(&properties, 0));
  if (!status.ok()) {
    return status;
  }
  const void* end = std::memchr(properties.name, '\0', sizeof(properties.name));
  const std::size_t length =
      end == nullptr ? sizeof(properties.name)
                     : static_cast<std::size_t>(static_cast<const char*>(end) -
                                                properties.name);
  return DeviceInfo(std::string_view(properties.name, length), properties.major,
                    properties.minor,
                    static_cast<std::int64_t>(properties.totalGlobalMem));
#else
  return NoDevice();
#endif
}

Status Fence(MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return Status::Ok();
  }
  Status status = DeviceStatus();
  if (!status.ok()) {
    return status;
  }
#ifdef IMCE_RUNTIME_CUDA
  return CudaStatus(cudaDeviceSynchronize());
#else
  return NoDevice();
#endif
}

namespace internal_buffer {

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
  Status status = DeviceStatus();
  if (!status.ok()) {
    return status;
  }
#ifdef IMCE_RUNTIME_CUDA
  if (bytes == 0) {
    return static_cast<void*>(nullptr);
  }
  // Allocated and zeroed on the allocation stream, which is then waited
  // for: CreateBuffer returns with the memory zeroed and no work pending,
  // and it does not wait for the work on the default stream (ADR 0012
  // item 4: no implicit synchronisation), which cudaMalloc may do.
  const AllocationStream& allocation = TheAllocationStream();
  if (allocation.error != cudaSuccess) {
    return CudaStatus(allocation.error);
  }
  void* memory = nullptr;
  status = CudaStatus(cudaMallocAsync(&memory, bytes, allocation.stream));
  if (!status.ok()) {
    return status;
  }
  status = CudaStatus(cudaMemsetAsync(memory, 0, bytes, allocation.stream));
  if (status.ok()) {
    status = CudaStatus(cudaStreamSynchronize(allocation.stream));
  }
  if (!status.ok()) {
    static_cast<void>(cudaFreeAsync(memory, allocation.stream));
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
  // Released after the device work launched before it, without waiting
  // for that work (cudaFree may wait).
  static_cast<void>(cudaFreeAsync(data, nullptr));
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
  Status status = DeviceStatus();
  if (!status.ok()) {
    return status;
  }
#ifdef IMCE_RUNTIME_CUDA
  // Waits for work launched before the copy, copies, then waits for the
  // copy: a device-to-device cudaMemcpy may return before it completes.
  status = CudaStatus(cudaDeviceSynchronize());
  if (status.ok() && bytes != 0) {
    status =
        CudaStatus(cudaMemcpy(destination, source, bytes, cudaMemcpyDefault));
    if (status.ok()) {
      status = CudaStatus(cudaDeviceSynchronize());
    }
  }
  return status;
#else
  return NoDevice();
#endif
}

}  // namespace internal_buffer

namespace internal_parallel {

Status CheckSpaces(MemorySpace space,
                   std::initializer_list<ViewSpace> views) noexcept {
  for (const ViewSpace& view : views) {
    if (view.space() != space) {
      return Status(ErrorCode::kMemoryAccess,
                    "a view is not in the space where the work executes");
    }
  }
  return space == MemorySpace::kDevice ? DeviceStatus() : Status::Ok();
}

Status TakeLastError() noexcept {
#ifdef IMCE_RUNTIME_CUDA
  return CudaStatus(cudaGetLastError());
#else
  return Status::Ok();
#endif
}

}  // namespace internal_parallel
}  // namespace imce
