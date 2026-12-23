// SPDX-License-Identifier: Apache-2.0
// Tests of the execution context, streams and Fence of execution model 2
// (CTX-F-EXEC-2 A1 and A3): what a context carries (space, device, stream,
// determinism, host backend, threads, process group), that the device and
// the process group are values of the context rather than assumptions
// (devices other than 0 are refused, not mapped to device 0), and which
// backend OpenMP resolves to in this build. In a CUDA build (nvcc) the
// device cases require the device; in a CPU-only build they must be
// refused with kUnavailable.
#include "imce/foundation/runtime/exec2/context.h"

#include <gtest/gtest.h>

#include <type_traits>
#include <utility>

#include "exec2_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/execute.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

#ifdef IMCE_EXEC2_REQUIRE_DEVICE
#include <cuda_runtime_api.h>
#include <driver_types.h>

#include <chrono>
#include <vector>
#endif

namespace {

using imce::Determinism;
using imce::ErrorCode;
using imce::ExecutionContext;
using imce::HostBackend;
using imce::index_t;
using imce::MemorySpace;
using imce::ProcessGroup;
using imce::Range;
using imce::Result;
using imce::Stream;
using imce::SumReducer;
using imce::internal_exec2_test::kDeviceBuild;
using imce::internal_exec2_test::kOpenMPBuild;

TEST(Context, AHostContextCarriesItsSettings) {
  const ExecutionContext host = ExecutionContext::Host();
  EXPECT_EQ(host.space(), MemorySpace::kHost);
  EXPECT_EQ(host.device(), 0);
  EXPECT_EQ(host.native_stream(), nullptr);
  EXPECT_EQ(host.determinism(), Determinism::kReproducible);
  EXPECT_EQ(host.host_backend(), HostBackend::kAutomatic);
  EXPECT_EQ(host.threads(), 0);
  const ExecutionContext threads =
      ExecutionContext::Host(HostBackend::kOpenMP, 6);
  EXPECT_EQ(threads.host_backend(), HostBackend::kOpenMP);
  EXPECT_EQ(threads.threads(), 6);
  const ExecutionContext unordered =
      threads.WithDeterminism(Determinism::kUnordered);
  EXPECT_EQ(unordered.determinism(), Determinism::kUnordered);
  EXPECT_EQ(unordered.threads(), 6);
  EXPECT_EQ(threads.determinism(), Determinism::kReproducible);
}

TEST(Context, ADeviceContextCarriesItsDevice) {
  const ExecutionContext device = ExecutionContext::Device();
  EXPECT_EQ(device.space(), MemorySpace::kDevice);
  EXPECT_EQ(device.device(), 0);
  EXPECT_EQ(device.native_stream(), nullptr);
  EXPECT_EQ(device.determinism(), Determinism::kReproducible);
  EXPECT_EQ(ExecutionContext::Device(3).device(), 3);
}

TEST(Context, TheProcessGroupIsTheCallingProcessAlone) {
  static_assert(ProcessGroup::Self().size() == 1);
  static_assert(ProcessGroup::Self().rank() == 0);
  EXPECT_EQ(ExecutionContext::Host().processes().size(), 1);
  EXPECT_EQ(ExecutionContext::Device().processes().rank(), 0);
}

// 0 + 1 + ... + (n - 1) in `context` (a free function: nvcc refuses device
// lambdas in a private TestBody).
Result<double> SumOfIndices(const ExecutionContext& context, index_t n) {
  return imce::ParallelReduce(
      context, Range<1>(n), {}, SumReducer<double>{},
      [] IMCE_HOST_DEVICE(index_t i) { return static_cast<double>(i); });
}

// Writes 2 i to out[i] for i in [0, n) in `context`, waits for the
// context's fence and sums out in `context`.
Result<double> WriteAndSum(const ExecutionContext& context,
                           const imce::View<double>& out) {
  const index_t n = out.size();
  if (!imce::ParallelFor(context, Range<1>(n), {out},
                         [=] IMCE_HOST_DEVICE(index_t i) {
                           out[i] = static_cast<double>(2 * i);
                         })
           .ok()) {
    return imce::Status(ErrorCode::kInternal, "ParallelFor failed");
  }
  const imce::Status fence = imce::Fence(context);
  if (!fence.ok()) {
    return fence;
  }
  return imce::ParallelReduce(
      context, Range<1>(n), {out}, SumReducer<double>{},
      [=] IMCE_HOST_DEVICE(index_t i) { return out[i]; });
}

TEST(Context, TheAutomaticBackendIsOpenMPWhereCompiledIn) {
  EXPECT_EQ(imce::ResolveHostBackend(HostBackend::kAutomatic),
            kOpenMPBuild ? HostBackend::kOpenMP : HostBackend::kSerial);
  EXPECT_EQ(imce::ResolveHostBackend(HostBackend::kSerial),
            HostBackend::kSerial);
  EXPECT_EQ(imce::ResolveHostBackend(HostBackend::kOpenMP),
            HostBackend::kOpenMP);
  EXPECT_EQ(imce::HostBackendName(HostBackend::kAutomatic), "automatic");
  EXPECT_EQ(imce::HostBackendName(HostBackend::kSerial), "serial");
  EXPECT_EQ(imce::HostBackendName(HostBackend::kOpenMP), "openmp");
  const Result<double> sum =
      SumOfIndices(ExecutionContext::Host(HostBackend::kOpenMP), 4);
  if (kOpenMPBuild) {
    ASSERT_TRUE(sum.ok());
    EXPECT_EQ(*sum, 6.0);
  } else {
    EXPECT_EQ(sum.status().code(), ErrorCode::kUnavailable);
  }
}

TEST(Context, FenceOfTheHostReturnsAtOnce) {
  EXPECT_TRUE(imce::Fence(ExecutionContext::Host()).ok());
  EXPECT_EQ(
      imce::Fence(ExecutionContext::Host(HostBackend::kSerial, -1)).code(),
      ErrorCode::kInvalidArgument);
}

TEST(Context, OnlyDeviceZeroIsAccepted) {
  EXPECT_EQ(imce::Fence(ExecutionContext::Device(1)).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Fence(ExecutionContext::Device(-1)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::CreateStream(1).status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(imce::CreateStream(-1).status().code(),
            ErrorCode::kInvalidArgument);
  const imce::Status fence = imce::Fence(ExecutionContext::Device());
  if (kDeviceBuild) {
    EXPECT_TRUE(fence.ok()) << fence.message();
  } else {
    EXPECT_EQ(fence.code(), ErrorCode::kUnavailable);
  }
}

TEST(Stream, AStreamIsCreatedOnTheDeviceAndMoved) {
  static_assert(!std::is_copy_constructible_v<Stream>);
  Result<Stream> created = imce::CreateStream();
  if (!kDeviceBuild) {
    EXPECT_EQ(created.status().code(), ErrorCode::kUnavailable);
    return;
  }
  ASSERT_TRUE(created.ok()) << created.status().message();
  Stream stream = std::move(created).value();
  EXPECT_EQ(stream.device(), 0);
  void* const native = stream.native();
  EXPECT_NE(native, nullptr);
  const ExecutionContext context = ExecutionContext::Device(stream);
  EXPECT_EQ(context.space(), MemorySpace::kDevice);
  EXPECT_EQ(context.device(), 0);
  EXPECT_EQ(context.native_stream(), native);
  EXPECT_TRUE(imce::Fence(context).ok());
  Stream taken = std::move(stream);
  EXPECT_EQ(taken.native(), native);
  EXPECT_EQ(stream.native(), nullptr);  // NOLINT(bugprone-use-after-move)
  Result<Stream> other = imce::CreateStream();
  ASSERT_TRUE(other.ok());
  taken = std::move(other).value();
  EXPECT_NE(taken.native(), nullptr);
}

TEST(Stream, AStreamRunsParallelForAndParallelReduce) {
  if (!kDeviceBuild) {
    return;
  }
  Result<Stream> created = imce::CreateStream();
  ASSERT_TRUE(created.ok());
  const ExecutionContext context = ExecutionContext::Device(*created);
  Result<imce::Buffer<double>> out =
      imce::CreateBuffer<double>(MemorySpace::kDevice, 4096);
  ASSERT_TRUE(out.ok());
  const Result<double> sum = WriteAndSum(context, out->view());
  ASSERT_TRUE(sum.ok()) << sum.status().message();
  // 2 (0 + 1 + ... + 4095) = 4095 * 4096.
  EXPECT_EQ(*sum, 4095.0 * 4096.0);
}

#ifdef IMCE_EXEC2_REQUIRE_DEVICE
// Observes the device directly, in the CUDA build only.

// Device code that keeps the device busy for 1 s of the device's global
// timer, so that the host can observe the work outstanding; the test checks
// that its own host steps took less than kHostSteps, half the busy time.
constexpr unsigned long long kBusyNanoseconds = 1000000000ULL;
constexpr double kHostSteps = 0.5;  // seconds, half the busy time

IMCE_HOST_DEVICE void Busy() {
#ifdef __CUDA_ARCH__
  unsigned long long start = 0;
  asm volatile("mov.u64 %0, %%globaltimer;" : "=l"(start));
  unsigned long long now = start;
  while (now - start < kBusyNanoseconds) {
    asm volatile("mov.u64 %0, %%globaltimer;" : "=l"(now));
  }
#endif
}

// Seconds since `start`.
double Since(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
      .count();
}

// On a Stream of its own, after a first, successful Fence of the context
// (before the timing): launches busy work through ParallelFor and returns
// whether the launch was accepted and the stream then had work outstanding
// (cudaStreamQuery of that stream is cudaErrorNotReady, so the work went to
// it; the query does not wait); whether these host steps took less than
// kHostSteps; and whether, right after Fence of the context and before any
// other synchronisation, the stream had completed its work (cudaSuccess).
std::vector<bool> FenceAroundBusyWorkOnAStream() {
  Result<Stream> created = imce::CreateStream();
  if (!created.ok()) {
    return {};
  }
  const ExecutionContext context = ExecutionContext::Device(*created);
  auto* const native = static_cast<cudaStream_t>(created->native());
  std::vector<bool> seen;
  seen.push_back(imce::Fence(context).ok());
  const auto start = std::chrono::steady_clock::now();
  const bool launched =
      imce::ParallelFor(context, Range<1>(1), {}, [] IMCE_HOST_DEVICE(index_t) {
        Busy();
      }).ok();
  seen.push_back(launched && cudaStreamQuery(native) == cudaErrorNotReady);
  seen.push_back(Since(start) < kHostSteps);
  seen.push_back(imce::Fence(context).ok() &&
                 cudaStreamQuery(native) == cudaSuccess);
  return seen;
}

// ParallelFor puts the work on the context's stream and returns with it
// outstanding; Fence of the context waits for it.
TEST(Stream, FenceOfAStreamWaitsForTheWorkOnIt) {
  EXPECT_EQ(FenceAroundBusyWorkOnAStream(),
            (std::vector<bool>{true, true, true, true}));
}
#endif

}  // namespace
