// SPDX-License-Identifier: Apache-2.0
// Tests of ParallelFor, ParallelReduce, LinearCombination and Fence
// (CTX-F-RUNTIME A1): the same tests run on the host and on the device. In a
// CPU-only build the device cases check that device work is refused as
// unavailable; in a CUDA build (nvcc) they require the device. Expected
// values are exact: the two oracles of ADR 0012 item 7 and integer sums,
// all exactly representable in binary.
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
  const View<double> view = out.view();
  ASSERT_TRUE(
      imce::ParallelFor(space, kN, {view}, [=] IMCE_HOST_DEVICE(index_t i) {
        view[i] += (3.0 * static_cast<double>(i)) + 1.0;
      }).ok());
  const std::vector<double> values = Read(out);
  for (index_t i = 0; i < kN; ++i) {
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

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace,
                         testing::Values(MemorySpace::kHost,
                                         MemorySpace::kDevice),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

}  // namespace
