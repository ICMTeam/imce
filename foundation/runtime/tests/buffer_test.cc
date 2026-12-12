// SPDX-License-Identifier: Apache-2.0
// Tests of Buffer, View and Copy (CTX-F-RUNTIME A2): buffers in each space,
// explicit copies between spaces, and the refusal of host access to device
// memory. Expected values are the data the tests write.
#include "imce/foundation/runtime/buffer.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "test_spaces.h"

#ifndef NDEBUG
#include <csignal>  // the debug-only death tests
#endif

namespace {

using imce::Buffer;
using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::Result;
using imce::View;
using imce::internal_runtime_test::kDeviceBuild;
using imce::internal_runtime_test::Runs;
using imce::internal_runtime_test::SpaceSuffix;

static_assert(!std::is_copy_constructible_v<Buffer<double>>);
static_assert(!std::is_copy_assignable_v<Buffer<double>>);
static_assert(std::is_nothrow_move_constructible_v<Buffer<double>>);
static_assert(imce::BufferElement<double>);
static_assert(imce::BufferElement<std::int32_t>);
static_assert(!imce::BufferElement<const double>);
static_assert(!imce::BufferElement<double&>);

// A host buffer holding `values`.
Buffer<double> HostBuffer(std::initializer_list<double> values) {
  Result<Buffer<double>> buffer = imce::CreateBuffer<double>(
      MemorySpace::kHost, static_cast<index_t>(values.size()));
  EXPECT_TRUE(buffer.ok());
  const View<double> view = buffer->view();
  index_t i = 0;
  for (const double value : values) {
    view[i++] = value;
  }
  return std::move(buffer).value();
}

// In a build without the device, a device buffer is refused.
void ExpectUnavailable(MemorySpace space) {
  const Result<Buffer<double>> buffer = imce::CreateBuffer<double>(space, 1);
  ASSERT_FALSE(buffer.ok());
  EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
}

TEST(Buffer, DeviceAvailabilityMatchesTheBuild) {
  EXPECT_EQ(imce::DeviceAvailable(), kDeviceBuild);
}

class BufferInSpace : public testing::TestWithParam<MemorySpace> {};

TEST_P(BufferInSpace, CreateGivesZeroedElements) {
  const MemorySpace space = GetParam();
  Result<Buffer<double>> buffer = imce::CreateBuffer<double>(space, 5);
  if (!Runs(space)) {
    ASSERT_FALSE(buffer.ok());
    EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
    return;
  }
  ASSERT_TRUE(buffer.ok());
  EXPECT_EQ(buffer->space(), space);
  EXPECT_EQ(buffer->size(), 5);
  Buffer<double> host = HostBuffer({9, 9, 9, 9, 9});
  ASSERT_TRUE(imce::Copy(*buffer, host).ok());
  // Every byte, not the value: -0.0 equals 0.0 but has its sign bit set.
  for (index_t i = 0; i < 5; ++i) {
    std::array<unsigned char, sizeof(double)> bytes{};
    std::memcpy(bytes.data(), host.view().data() + i, sizeof(double));
    for (const unsigned char byte : bytes) {
      EXPECT_EQ(byte, 0U) << i;
    }
  }
}

TEST_P(BufferInSpace, CopyThereAndBackKeepsTheData) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    ExpectUnavailable(space);
    return;
  }
  const Buffer<double> source = HostBuffer({1.5, -2.0, 1e300, 0.1});
  Result<Buffer<double>> there = imce::CreateBuffer<double>(space, 4);
  Result<Buffer<double>> again = imce::CreateBuffer<double>(space, 4);
  ASSERT_TRUE(there.ok());
  ASSERT_TRUE(again.ok());
  ASSERT_TRUE(imce::Copy(source, *there).ok());
  ASSERT_TRUE(imce::Copy(*there, *again).ok());
  Buffer<double> back = HostBuffer({0, 0, 0, 0});
  ASSERT_TRUE(imce::Copy(*again, back).ok());
  const double expected[] = {1.5, -2.0, 1e300, 0.1};
  for (index_t i = 0; i < 4; ++i) {
    EXPECT_EQ(back.view()[i], expected[i]) << i;
  }
}

TEST_P(BufferInSpace, CopyOfUnequalSizesIsRefused) {
  const MemorySpace space = GetParam();
  const Buffer<double> source = HostBuffer({1, 2, 3});
  Buffer<double> destination = HostBuffer({7, 7});
  if (Runs(space)) {
    Result<Buffer<double>> created = imce::CreateBuffer<double>(space, 2);
    ASSERT_TRUE(created.ok());
    destination = std::move(created).value();
  }
  const imce::Status status = imce::Copy(source, destination);
  EXPECT_EQ(status.code(), ErrorCode::kShape);
}

TEST_P(BufferInSpace, HostViewOfDeviceMemoryIsRefused) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    ExpectUnavailable(space);
    return;
  }
  Result<Buffer<double>> buffer = imce::CreateBuffer<double>(space, 3);
  ASSERT_TRUE(buffer.ok());
  const Result<View<double>> view = buffer->HostView();
  if (space == MemorySpace::kHost) {
    ASSERT_TRUE(view.ok());
    EXPECT_EQ(view->size(), 3);
  } else {
    ASSERT_FALSE(view.ok());
    EXPECT_EQ(view.status().code(), ErrorCode::kMemoryAccess);
  }
}

INSTANTIATE_TEST_SUITE_P(Spaces, BufferInSpace,
                         testing::Values(MemorySpace::kHost,
                                         MemorySpace::kDevice),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

TEST(Buffer, InvalidSizesAreRefused) {
  const Result<Buffer<double>> negative =
      imce::CreateBuffer<double>(MemorySpace::kHost, -1);
  ASSERT_FALSE(negative.ok());
  EXPECT_EQ(negative.status().code(), ErrorCode::kInvalidArgument);
  const Result<Buffer<double>> huge = imce::CreateBuffer<double>(
      MemorySpace::kHost, std::numeric_limits<index_t>::max() / 4);
  ASSERT_FALSE(huge.ok());
  EXPECT_EQ(huge.status().code(), ErrorCode::kOverflow);
}

TEST(Buffer, EmptyBuffersAndViews) {
  Result<Buffer<double>> empty =
      imce::CreateBuffer<double>(MemorySpace::kHost, 0);
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(empty->size(), 0);
  EXPECT_EQ(empty->view().data(), nullptr);
  const Buffer<double> other;
  EXPECT_TRUE(imce::Copy(*empty, *empty).ok());
  EXPECT_EQ(other.size(), 0);
}

TEST(Buffer, MoveLeavesTheSourceEmpty) {
  Buffer<double> source = HostBuffer({4, 5});
  const double* data = source.view().data();
  Buffer<double> destination(std::move(source));
  EXPECT_EQ(destination.view().data(), data);
  EXPECT_EQ(destination.view()[1], 5.0);
  // The moved-from state is specified (buffer.h).
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(source.size(), 0);
  Buffer<double>& alias = destination;
  destination = std::move(alias);
  EXPECT_EQ(destination.view()[0], 4.0);
}

TEST(View, SubviewsShareTheElements) {
  Buffer<double> buffer = HostBuffer({1, 2, 4, 8});
  const View<double> tail = buffer.view().Sub(1, 3);
  EXPECT_EQ(tail.size(), 3);
  EXPECT_EQ(tail[0], 2.0);
  tail[2] = 16.0;
  EXPECT_EQ(buffer.view()[3], 16.0);
  EXPECT_EQ(buffer.view().Sub(4, 0).size(), 0);
}

#ifndef NDEBUG
// In a debug build, host code that subscripts a view of device memory
// aborts (buffer.h); the view below wraps host memory labelled device, so
// the check is shown without a device.
TEST(ViewDeathTest, HostAccessToDeviceMemoryAborts) {
  double value = 1.0;
  const View<double> device(&value, 1, MemorySpace::kDevice);
  EXPECT_EXIT(static_cast<void>(device[0]), testing::KilledBySignal(SIGABRT),
              R"(^IMCE assertion failed: space_ == MemorySpace::kHost at )"
              "[^:\n]*"  // the file name, on this line
              R"(buffer\.h:[0-9]+: host access to device memory)"
              "\n$");
}

TEST(ViewDeathTest, IndexOutsideTheViewAborts) {
  double values[2] = {1.0, 2.0};
  const View<double> view(values, 2, MemorySpace::kHost);
  EXPECT_EXIT(static_cast<void>(view[2]), testing::KilledBySignal(SIGABRT),
              R"(^IMCE assertion failed: index >= 0 && index < size_ at )"
              "[^:\n]*"  // the file name, on this line
              R"(buffer\.h:[0-9]+)"
              "\n$");
}
#endif

}  // namespace
