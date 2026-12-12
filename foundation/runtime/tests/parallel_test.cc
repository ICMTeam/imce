// SPDX-License-Identifier: Apache-2.0
// Tests of ParallelFor, ParallelReduce, LinearCombination and Fence
// (CTX-F-RUNTIME A1): the same tests run on the host and on the device. In a
// CPU-only build the device cases other than
// DeviceWorkIsRefusedWithoutTheDevice return at once, and that test checks that
// device work is refused as unavailable; in a CUDA build (nvcc) they require
// the device. Expected values are exact: the two oracles of ADR 0012 item 7 and
// integer sums, all exactly representable in binary.
#include "imce/foundation/runtime/parallel.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "test_spaces.h"

#ifdef IMCE_RUNTIME_REQUIRE_DEVICE
#include <cuda_runtime_api.h>
#include <driver_types.h>

#include <chrono>
#include <cstdlib>
#endif

namespace {

using imce::Buffer;
using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::Result;
using imce::View;
using imce::internal_runtime_test::Runs;
using imce::internal_runtime_test::SpaceSuffix;

// A buffer in `space` holding `values` (copied from the host).
Buffer<double> Filled(MemorySpace space, const std::vector<double>& values) {
  const auto size = static_cast<index_t>(values.size());
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, size);
  EXPECT_TRUE(host.ok());
  for (index_t i = 0; i < size; ++i) {
    host->view()[i] = values[static_cast<std::size_t>(i)];
  }
  Result<Buffer<double>> placed = imce::CreateBuffer<double>(space, size);
  EXPECT_TRUE(placed.ok());
  EXPECT_TRUE(imce::Copy(*host, *placed).ok());
  return std::move(placed).value();
}

// The elements of `buffer`, after the work in its space has completed.
std::vector<double> Read(const Buffer<double>& buffer) {
  EXPECT_TRUE(imce::Fence(buffer.space()).ok());
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, buffer.size());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(imce::Copy(buffer, *host).ok());
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(host->size()));
  for (index_t i = 0; i < host->size(); ++i) {
    values.push_back(host->view()[i]);
  }
  return values;
}

// Adds 1 to `*count`, atomically on the device, and returns the count
// before.
IMCE_HOST_DEVICE double CountVisit(double* count) {
#ifdef __CUDA_ARCH__
  return atomicAdd(count, 1.0);
#else
  const double before = *count;
  *count += 1.0;
  return before;
#endif
}

// A reduction term whose call operator is not const: i as a double.
struct NonConstIndexTerm {
  IMCE_HOST_DEVICE double operator()(index_t i) {
    return static_cast<double>(i);
  }
};

class InSpace : public testing::TestWithParam<MemorySpace> {};

// In a build without the device, each primitive refuses device work.
TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    EXPECT_TRUE(imce::Fence(space).ok());
    return;
  }
  EXPECT_EQ(
      imce::ParallelFor(space, 1, {}, [] IMCE_HOST_DEVICE(index_t) {}).code(),
      ErrorCode::kUnavailable);
  EXPECT_EQ(imce::ParallelReduce(space, 1, {},
                                 [] IMCE_HOST_DEVICE(index_t) { return 1.0; })
                .status()
                .code(),
            ErrorCode::kUnavailable);
  double value = 0.0;
  const View<double> device(&value, 1, space);
  EXPECT_EQ(imce::LinearCombination(1.0, device, 1.0, device, device).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Fence(space).code(), ErrorCode::kUnavailable);
}

TEST_P(InSpace, ParallelForVisitsEveryIndexOnce) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  constexpr index_t kN = 1000;
  Buffer<double> out = Filled(space, std::vector<double>(kN, 0.0));
  Buffer<double> visits = Filled(space, std::vector<double>(kN, 0.0));
  const View<double> view = out.view();
  const View<double> count = visits.view();
  // Each visit is counted atomically and only the first visitor of an
  // index writes it, so a repeated visit shows as a count above 1 and
  // cannot race on `view`.
  ASSERT_TRUE(imce::ParallelFor(space, kN, {view, count},
                                [=] IMCE_HOST_DEVICE(index_t i) {
                                  if (CountVisit(count.data() + i) == 0.0) {
                                    view[i] =
                                        (3.0 * static_cast<double>(i)) + 1.0;
                                  }
                                })
                  .ok());
  const std::vector<double> values = Read(out);
  const std::vector<double> counts = Read(visits);
  for (index_t i = 0; i < kN; ++i) {
    ASSERT_EQ(counts[static_cast<std::size_t>(i)], 1.0) << i;
    ASSERT_EQ(values[static_cast<std::size_t>(i)],
              (3.0 * static_cast<double>(i)) + 1.0)
        << i;
  }
}

// ADR 0012 prototype A: the forward difference of u = [1, 2, 4, 8] with
// h = 0.5, (u[i + 1] - u[i]) / h, through the fixed primitive, is
// [2, 4, 8].
TEST_P(InSpace, PrototypeAForwardDifference) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Buffer<double> u = Filled(space, {1, 2, 4, 8});
  Buffer<double> out = Filled(space, {0, 0, 0});
  const double h = 0.5;
  ASSERT_TRUE(imce::LinearCombination(1.0 / h, u.view().Sub(1, 3), -1.0 / h,
                                      u.view().Sub(0, 3), out.view())
                  .ok());
  EXPECT_EQ(Read(out), (std::vector<double>{2, 4, 8}));
}

// ADR 0012 prototype B: on the periodic grid x = 0, 1, 2, 3 (period 4) with
// u = [0, 2, 4, 6], linear interpolation at x - s for s = [0.25, 0.5, 1.25,
// 2.0] gives [1.5, 1.0, 1.5, 2.0], through ParallelFor.
TEST_P(InSpace, PrototypeBPeriodicGather) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Buffer<double> u = Filled(space, {0, 2, 4, 6});
  const Buffer<double> s = Filled(space, {0.25, 0.5, 1.25, 2.0});
  Buffer<double> out = Filled(space, {0, 0, 0, 0});
  const View<double> uv = u.view();
  const View<double> sv = s.view();
  const View<double> ov = out.view();
  ASSERT_TRUE(imce::ParallelFor(
                  space, 4, {uv, sv, ov},
                  [=] IMCE_HOST_DEVICE(index_t i) {
                    // x - s shifted by one period is positive, so the
                    // truncation below is the floor.
                    const double position =
                        static_cast<double>(i) - sv[i] + 4.0;
                    const auto cell = static_cast<index_t>(position);
                    const double weight = position - static_cast<double>(cell);
                    const index_t left = cell % 4;
                    const index_t right = (cell + 1) % 4;
                    ov[i] = ((1.0 - weight) * uv[left]) + (weight * uv[right]);
                  })
                  .ok());
  EXPECT_EQ(Read(out), (std::vector<double>{1.5, 1.0, 1.5, 2.0}));
}

TEST_P(InSpace, ParallelReduceSumsExactly) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  constexpr index_t kN = 100000;
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(kN));
  for (index_t i = 0; i < kN; ++i) {
    values.push_back(static_cast<double>(i));
  }
  const Buffer<double> x = Filled(space, values);
  const View<double> view = x.view();
  const Result<double> sum = imce::ParallelReduce(
      space, kN, {view}, [=] IMCE_HOST_DEVICE(index_t i) { return view[i]; });
  ASSERT_TRUE(sum.ok());
  // 0 + 1 + ... + (n - 1) = n (n - 1) / 2, exact in double below 2^53.
  EXPECT_EQ(*sum, 4999950000.0);
  const Result<double> empty = imce::ParallelReduce(
      space, 0, {view}, [=] IMCE_HOST_DEVICE(index_t i) { return view[i]; });
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(*empty, 0.0);
  // A term with a non-const call operator is accepted as on the host.
  const Result<double> by_functor =
      imce::ParallelReduce(space, kN, {}, NonConstIndexTerm{});
  ASSERT_TRUE(by_functor.ok());
  EXPECT_EQ(*by_functor, 4999950000.0);
}

TEST_P(InSpace, ViewsFromAnotherSpaceAreRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  double value = 0.0;
  const View<double> foreign(&value, 1, other);
  EXPECT_EQ(
      imce::ParallelFor(space, 1, {foreign}, [] IMCE_HOST_DEVICE(index_t) {})
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(imce::ParallelReduce(space, 1, {foreign},
                                 [] IMCE_HOST_DEVICE(index_t) { return 0.0; })
                .status()
                .code(),
            ErrorCode::kMemoryAccess);
  // The views are refused before any work is launched, so `local` (host
  // memory labelled with `space`) is never read.
  double local_value = 0.0;
  const View<double> local(&local_value, 1, space);
  EXPECT_EQ(imce::LinearCombination(1.0, foreign, 1.0, local, local).code(),
            ErrorCode::kMemoryAccess);
}

TEST_P(InSpace, InvalidLengthsAreRefused) {
  const MemorySpace space = GetParam();
  EXPECT_EQ(
      imce::ParallelFor(space, -1, {}, [] IMCE_HOST_DEVICE(index_t) {}).code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::ParallelReduce(space, -1, {},
                                 [] IMCE_HOST_DEVICE(index_t) { return 0.0; })
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  double values[3] = {};
  const View<double> three(values, 3, MemorySpace::kHost);
  const View<double> two(values, 2, MemorySpace::kHost);
  EXPECT_EQ(imce::LinearCombination(1.0, three, 1.0, two, three).code(),
            ErrorCode::kShape);
}

// The output of LinearCombination may be an operand itself, but not a
// shifted part of one: that is refused before anything runs, whichever
// operand it overlaps.
TEST_P(InSpace, PartialOverlapOfOutputAndOperandIsRefused) {
  const MemorySpace space = GetParam();
  double raw[8] = {};
  View<double> all(raw, 8, space);
  Buffer<double> owned;
  if (Runs(space)) {
    Result<Buffer<double>> created = imce::CreateBuffer<double>(space, 8);
    ASSERT_TRUE(created.ok());
    owned = std::move(created).value();
    all = owned.view();
  }
  const View<double> out = all.Sub(4, 2);
  // x overlaps the output, y does not.
  EXPECT_EQ(imce::LinearCombination(1.0, all.Sub(3, 2), 1.0, all.Sub(0, 2), out)
                .code(),
            ErrorCode::kInvalidArgument);
  // y overlaps the output, x does not.
  EXPECT_EQ(imce::LinearCombination(1.0, all.Sub(0, 2), 1.0, all.Sub(5, 2), out)
                .code(),
            ErrorCode::kInvalidArgument);
  // Disjoint views are accepted (refused only as unavailable where the
  // device is absent).
  EXPECT_EQ(imce::LinearCombination(1.0, all.Sub(0, 2), 1.0, all.Sub(2, 2), out)
                .code(),
            Runs(space) ? ErrorCode::kOk : ErrorCode::kUnavailable);
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  Buffer<double> x = Filled(space, {1, 2, 3});
  const Buffer<double> y = Filled(space, {10, 20, 30});
  ASSERT_TRUE(
      imce::LinearCombination(2.0, x.view(), 1.0, y.view(), x.view()).ok());
  EXPECT_EQ(Read(x), (std::vector<double>{12, 24, 36}));
  ASSERT_TRUE(imce::Fence(space).ok());
}

#ifdef IMCE_RUNTIME_REQUIRE_DEVICE
// Tests that observe the device directly, in the CUDA build only.

// Device code that keeps the device busy for 1 s of the device's global
// timer, so that the host can observe the work outstanding (queued or
// running): each test below checks that its own host steps took less than
// kHostSteps, half the busy time.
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

// After a first, successful Fence (before the timing), launches busy
// work and records an event after it on the default stream (where the
// runtime launches), then creates and destroys a device buffer. Returns
// whether the first Fence succeeded; whether the work was outstanding
// (cudaEventQuery is cudaErrorNotReady; the query does not wait) after the
// launch and after each of the two; whether these host steps took less
// than kHostSteps; and whether after Fence the event has completed
// (cudaSuccess).
std::vector<bool> AllocateAndFenceAroundBusyWork() {
  cudaEvent_t done = nullptr;
  if (cudaEventCreateWithFlags(&done, cudaEventDisableTiming) != cudaSuccess) {
    return {};
  }
  const auto outstanding = [&done] {
    return cudaEventQuery(done) == cudaErrorNotReady;
  };
  std::vector<bool> seen;
  // As in FaultThenFence: one-time CUDA set-up happens before the timing.
  seen.push_back(imce::Fence(MemorySpace::kDevice).ok());
  const auto start = std::chrono::steady_clock::now();
  const bool launched =
      imce::ParallelFor(MemorySpace::kDevice, 1, {},
                        [] IMCE_HOST_DEVICE(index_t) { Busy(); })
          .ok();
  seen.push_back(launched && cudaEventRecord(done, nullptr) == cudaSuccess &&
                 outstanding());
  {
    const Result<Buffer<double>> buffer =
        imce::CreateBuffer<double>(MemorySpace::kDevice, 1000);
    seen.push_back(buffer.ok() && outstanding());
  }
  seen.push_back(outstanding());
  seen.push_back(Since(start) < kHostSteps);
  seen.push_back(imce::Fence(MemorySpace::kDevice).ok() &&
                 cudaEventQuery(done) == cudaSuccess);
  static_cast<void>(cudaEventDestroy(done));
  return seen;
}

// ParallelFor returns with the work outstanding, creating and destroying a
// device buffer do not wait for it, and Fence does.
TEST(Device, OnlyFenceWaitsForTheWork) {
  EXPECT_EQ(AllocateAndFenceAroundBusyWork(),
            (std::vector<bool>{true, true, true, true, true, true}));
}

// Launches device work that, after Busy(), writes through a null pointer
// (a CUDA illegal-address error), then fences twice. Returns 0 when the
// launch was accepted, ParallelFor returned less than kHostSteps after
// the timing started (Fence is called next), and both fences report that
// error (the second because the error leaves the CUDA context unusable),
// else 1.
int FaultThenFence() {
  // A first Fence, before the timing, so that one-time CUDA set-up (which
  // takes a while) is not part of the time measured for the steps below.
  if (!imce::Fence(MemorySpace::kDevice).ok()) {
    return 1;
  }
  const auto start = std::chrono::steady_clock::now();
  const imce::Launched launched = imce::ParallelFor(
      MemorySpace::kDevice, 1, {}, [] IMCE_HOST_DEVICE(index_t) {
        Busy();
#ifdef __CUDA_ARCH__
        *static_cast<volatile int*>(nullptr) = 1;
#endif
      });
  const bool in_time = Since(start) < kHostSteps;
  const imce::Status first = imce::Fence(MemorySpace::kDevice);
  const imce::Status second = imce::Fence(MemorySpace::kDevice);
  const auto reports = [](const imce::Status& status) {
    return status.code() == ErrorCode::kProvider &&
           status.provider() == "cuda" &&
           status.native_code() == cudaErrorIllegalAddress;
  };
  return launched.ok() && in_time && reports(first) && reports(second) ? 0 : 1;
}

// An error of device work is reported by Fence. The error leaves the
// device unusable for the process, so the test runs in a child process
// started afresh (the threadsafe death-test style).
TEST(FenceDeathTest, AnErrorOfTheWorkIsReportedByFence) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  EXPECT_EXIT(std::_Exit(FaultThenFence()), testing::ExitedWithCode(0), "");
}

// Fails a device allocation, then launches work and returns what it
// wrote. (A free function: nvcc refuses a device lambda in the private
// TestBody of a TEST.)
std::vector<double> FailAnAllocationThenLaunch() {
  // 2^40 doubles (8 TiB) is more than the device has.
  EXPECT_EQ(imce::CreateBuffer<double>(MemorySpace::kDevice, index_t{1} << 40)
                .status()
                .code(),
            ErrorCode::kAllocation);
  Buffer<double> out = Filled(MemorySpace::kDevice, {0, 0});
  const View<double> view = out.view();
  EXPECT_TRUE(imce::ParallelFor(MemorySpace::kDevice, 2, {view},
                                [=] IMCE_HOST_DEVICE(index_t i) {
                                  view[i] = static_cast<double>(i) + 1.0;
                                })
                  .ok());
  return Read(out);
}

// A device allocation that fails is reported once, by CreateBuffer, and
// not again by the next launch.
TEST(Device, AFailedAllocationIsNotReportedAgain) {
  EXPECT_EQ(FailAnAllocationThenLaunch(), (std::vector<double>{1, 2}));
}
#endif

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace,
                         testing::Values(MemorySpace::kHost,
                                         MemorySpace::kDevice),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

}  // namespace
