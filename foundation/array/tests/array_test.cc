// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/dense/layout_view_test.cc
// Tests of Array and ArrayView (CTX-F-ARRAY A1 and A2): the same tests run
// in every memory space of foundation.runtime. Values reach an array in
// another space, and come back, only through explicit copies. In a CPU-only
// build the device cases check that device arrays are refused as
// unavailable; the refusals that need no device memory are checked for every
// space on host memory labelled with the space. Expected values are stated
// by hand from the left and right layouts.
#include "imce/foundation/array/array.h"

#include <gtest/gtest.h>

#include <array>
#include <utility>
#include <vector>

#include "array_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

#ifndef NDEBUG
#include <csignal>  // the debug-only death tests
#include <limits>
#endif

namespace {

using imce::Array;
using imce::ArrayView;
using imce::ErrorCode;
using imce::index_t;
using imce::Layout;
using imce::LayoutKind;
using imce::LayoutLeft;
using imce::LayoutRight;
using imce::MemorySpace;
using imce::Result;
using imce::View;
using imce::internal_array_test::AllSpaces;
using imce::internal_array_test::Placed;
using imce::internal_array_test::Runs;
using imce::internal_array_test::Shape;
using imce::internal_array_test::SpaceSuffix;
using imce::internal_array_test::Storage;

class InSpace : public testing::TestWithParam<MemorySpace> {};

// In a build without the device, a device array is refused.
TEST_P(InSpace, DeviceArraysAreRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    EXPECT_TRUE((imce::CreateArray<double>(space, Shape(2, 3)).ok()));
    return;
  }
  EXPECT_EQ((imce::CreateArray<double>(space, Shape(2, 3)).status().code()),
            ErrorCode::kUnavailable);
}

TEST_P(InSpace, ANewArrayIsZeroInItsLayout) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const Result<Array<double, 2>> left =
      imce::CreateArray<double>(space, Shape(2, 3));
  ASSERT_TRUE(left.ok());
  EXPECT_EQ(left->space(), space);
  EXPECT_EQ(left->size(), 6);
  EXPECT_EQ(left->layout().kind(), LayoutKind::kLeft);
  EXPECT_EQ(left->layout().stride(0), 1);
  EXPECT_EQ(left->layout().stride(1), 2);
  EXPECT_EQ(left->buffer().size(), 6);
  EXPECT_EQ(left->buffer().space(), space);
  EXPECT_EQ(Storage(*left), std::vector<double>(6, 0.0));
  const Result<Array<double, 2>> right =
      imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  ASSERT_TRUE(right.ok());
  EXPECT_EQ(right->layout().kind(), LayoutKind::kRight);
  EXPECT_EQ(right->layout().stride(0), 3);
  EXPECT_EQ(right->layout().stride(1), 1);
  EXPECT_EQ(right->buffer().size(), 6);
  EXPECT_EQ(right->buffer().space(), space);
  EXPECT_EQ(Storage(*right), std::vector<double>(6, 0.0));
  // An array without elements allocates nothing: its buffer is empty.
  const Result<Array<double, 2>> empty =
      imce::CreateArray<double>(space, Shape(0, 3));
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(empty->size(), 0);
  EXPECT_EQ(empty->space(), space);
  EXPECT_EQ(empty->buffer().size(), 0);
  EXPECT_EQ(empty->buffer().view().data(), nullptr);
  EXPECT_EQ(empty->view().data(), nullptr);
}

TEST_P(InSpace, ACopyToTheSpaceAndBackKeepsTheElements) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const std::vector<double> values = {1, 2, 3, 4, 5, 6};
  EXPECT_EQ(Storage(Placed<LayoutLeft>(space, Shape(2, 3), values)), values);
  EXPECT_EQ(Storage(Placed<LayoutRight>(space, Shape(3, 2), values)), values);
}

TEST_P(InSpace, ACopyBetweenDifferentExtentsIsAShapeError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const Array<double, 2> source =
      Placed<LayoutLeft>(MemorySpace::kHost, Shape(2, 3), {1, 2, 3, 4, 5, 6});
  Array<double, 2> target = *imce::CreateArray<double>(space, Shape(3, 2));
  EXPECT_EQ(imce::Copy(source, target).code(), ErrorCode::kShape);
  EXPECT_EQ(Storage(target), std::vector<double>(6, 0.0));  // unchanged
}

TEST_P(InSpace, ACopyBetweenDifferentLayoutsIsRefused) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const Array<double, 2> source =
      Placed<LayoutLeft>(MemorySpace::kHost, Shape(2, 3), {1, 2, 3, 4, 5, 6});
  Array<double, 2> target =
      *imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  EXPECT_EQ(imce::Copy(source, target).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Storage(target), std::vector<double>(6, 0.0));  // unchanged
  // With one dimension of extent above 1, left and right map alike.
  const Array<double, 2> row =
      Placed<LayoutLeft>(MemorySpace::kHost, Shape(1, 3), {7, 8, 9});
  Array<double, 2> row_right =
      *imce::CreateArray<double>(space, Shape(1, 3), LayoutRight{});
  EXPECT_TRUE(imce::Copy(row, row_right).ok());
  EXPECT_EQ(Storage(row_right), (std::vector<double>{7, 8, 9}));
}

TEST_P(InSpace, HostViewRefusesDeviceMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const Array<double, 2> array = *imce::CreateArray<double>(space, Shape(2, 2));
  const Result<ArrayView<double, 2>> view = array.HostView();
  if (space == MemorySpace::kHost) {
    ASSERT_TRUE(view.ok());
    EXPECT_EQ(view->data(), array.view().data());
  } else {
    EXPECT_EQ(view.status().code(), ErrorCode::kMemoryAccess);
  }
}

TEST_P(InSpace, ASubviewReachesItsPartOfTheArray) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  // A 3 x 4 left array (offset i + 3j); the 2 x 2 part at (1, 1) holds the
  // offsets 4, 5, 7 and 8.
  const Array<double, 2> array = *imce::CreateArray<double>(space, Shape(3, 4));
  const std::array<index_t, 2> at = {1, 1};
  const Result<ArrayView<double, 2>> part =
      imce::Subview(array.view(), at, Shape(2, 2));
  ASSERT_TRUE(part.ok());
  EXPECT_EQ(part->space(), space);
  EXPECT_EQ(part->layout().stride(0), 1);
  EXPECT_EQ(part->layout().stride(1), 3);
  EXPECT_EQ(part->layout().required_span(), 5);
  ASSERT_TRUE(imce::Fill(*part, 9.0).ok());
  EXPECT_EQ(Storage(array),
            (std::vector<double>{0, 0, 0, 0, 9, 9, 0, 9, 9, 0, 0, 0}));
}

TEST_P(InSpace, ViewsRefuseWhatTheirLayoutCannotReach) {
  // Host memory labelled with the space: the refusals need no device.
  const MemorySpace space = GetParam();
  std::array<double, 6> memory = {};
  const View<double> elements(memory.data(), 6, space);
  const Layout<2> layout = *imce::MakeLayout(Shape(2, 3));
  const Result<ArrayView<double, 2>> view =
      imce::MakeArrayView(elements, layout);
  ASSERT_TRUE(view.ok());
  EXPECT_EQ(view->space(), space);
  EXPECT_EQ(view->elements().size(), 6);
  // Memory shorter than the span.
  EXPECT_EQ(imce::MakeArrayView(elements.Sub(0, 5), layout).status().code(),
            ErrorCode::kShape);
  // The bound is the span, not the number of elements: extent 3 with
  // stride 2 reaches the offsets 0, 2 and 4, so it needs five elements.
  const Layout<1> spaced =
      *imce::MakeLayout(Shape(3), imce::LayoutStride<1>{{2}});
  EXPECT_EQ(imce::MakeArrayView(elements.Sub(0, 4), spaced).status().code(),
            ErrorCode::kShape);
  EXPECT_TRUE(imce::MakeArrayView(elements.Sub(0, 5), spaced).ok());
  // Parts beyond the extents, or at a negative offset.
  const std::array<index_t, 2> origin = {0, 0};
  const std::array<index_t, 2> inside = {1, 2};
  const std::array<index_t, 2> negative = {-1, 0};
  const std::array<index_t, 2> beyond = {3, 0};
  EXPECT_EQ(imce::Subview(*view, origin, Shape(2, 4)).status().code(),
            ErrorCode::kIndex);
  EXPECT_EQ(imce::Subview(*view, inside, Shape(1, 2)).status().code(),
            ErrorCode::kIndex);
  EXPECT_EQ(imce::Subview(*view, negative, Shape(1, 1)).status().code(),
            ErrorCode::kIndex);
  EXPECT_EQ(imce::Subview(*view, beyond, Shape(0, 1)).status().code(),
            ErrorCode::kIndex);
  // An empty part at the end is allowed.
  const std::array<index_t, 2> end = {2, 3};
  const Result<ArrayView<double, 2>> empty =
      imce::Subview(*view, end, Shape(0, 0));
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(empty->size(), 0);
  EXPECT_EQ(empty->data(), nullptr);
  // Checked host access.
  const Result<double*> element = view->At(inside);
  if (space == MemorySpace::kHost) {
    ASSERT_TRUE(element.ok());
    EXPECT_EQ(*element, memory.data() + 5);  // 1 + 2 * 2
    const std::array<index_t, 2> outside = {2, 0};
    EXPECT_EQ(view->At(outside).status().code(), ErrorCode::kIndex);
  } else {
    EXPECT_EQ(element.status().code(), ErrorCode::kMemoryAccess);
  }
}

// Coordinate subscripts follow the layout where the work runs: two
// writes through operator() in work of the space, read back by Copy.
TEST_P(InSpace, SubscriptsFollowTheLayout) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceArraysAreRefusedWithoutTheDevice
  }
  const Array<double, 2> array =
      *imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  const ArrayView<double, 2> right = array.view();
  ASSERT_TRUE(imce::ParallelFor(space, 1, {right.elements()},
                                [=] IMCE_HOST_DEVICE(index_t) {
                                  right(1, 0) = 4.0;  // offset 3
                                  right(0, 2) = 2.0;  // offset 2
                                })
                  .ok());
  EXPECT_EQ(Storage(array), (std::vector<double>{0, 0, 2, 4, 0, 0}));
  // AtLinear numbers the coordinates with the first index fastest, whatever
  // the layout: element 1 is (1, 0), element 4 is (0, 2).
  const Array<double, 1> probe = *imce::CreateArray<double>(space, Shape(2));
  const ArrayView<double, 1> read = probe.view();
  ASSERT_TRUE(imce::ParallelFor(space, 1, {right.elements(), read.elements()},
                                [=] IMCE_HOST_DEVICE(index_t) {
                                  read(0) = right.AtLinear(1);
                                  read(1) = right.AtLinear(4);
                                })
                  .ok());
  EXPECT_EQ(Storage(probe), (std::vector<double>{4, 2}));
}

// CreateArray refuses a byte count beyond the index range in every space:
// the count is checked before anything is allocated.
TEST_P(InSpace, ABufferBeyondTheByteRangeIsAnOverflow) {
  const MemorySpace space = GetParam();
  const Result<imce::Extents<2>> extents =
      imce::MakeExtents(index_t{1} << 31, index_t{1} << 31);
  ASSERT_TRUE(extents.ok());
  EXPECT_EQ(imce::CreateArray<double>(space, *extents).status().code(),
            ErrorCode::kOverflow);
}

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace, testing::ValuesIn(AllSpaces()),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

TEST(Array, MovingLeavesTheSourceEmpty) {
  Array<double, 1> array =
      *imce::CreateArray<double>(MemorySpace::kHost, Shape(4));
  double* const data = array.view().data();
  Array<double, 1> moved = std::move(array);
  EXPECT_EQ(moved.view().data(), data);
  EXPECT_EQ(moved.size(), 4);
  // The moved-from state is specified: an empty host array (array.h).
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(array.size() == 0 && array.buffer().size() == 0 &&
              array.view().data() == nullptr &&
              array.space() == MemorySpace::kHost);
  Array<double, 1> other =
      *imce::CreateArray<double>(MemorySpace::kHost, Shape(2));
  other = std::move(moved);
  EXPECT_EQ(other.view().data(), data);
  EXPECT_EQ(other.size(), 4);
  // The moved-from state is specified: an empty host array (array.h).
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(moved.size(), 0);
  Array<double, 1>& alias = other;
  other = std::move(alias);
  EXPECT_EQ(other.view().data(), data);
}

#ifndef NDEBUG
// In a debug build, host code that subscripts a view of device memory
// aborts; the view below wraps host memory labelled device, so the check is
// shown without a device.
TEST(ArrayViewDeathTest, HostAccessToDeviceMemoryAborts) {
  double value = 1.0;
  const ArrayView<double, 1> device =
      *imce::MakeArrayView(View<double>(&value, 1, MemorySpace::kDevice),
                           *imce::MakeLayout(Shape(1)));
  EXPECT_EXIT(static_cast<void>(device(0)), testing::KilledBySignal(SIGABRT),
              R"(^IMCE assertion failed: space_ == MemorySpace::kHost at )"
              "[^:\n]*"  // the file name, on this line
              R"(array_view\.h:[0-9]+: host access to device memory)"
              "\n$");
}

// In a layout without elements, every subscript is outside the extents;
// it is reported before an offset (here 2 times the largest stride) is
// computed.
TEST(ArrayViewDeathTest, ASubscriptOfAnEmptyLayoutAborts) {
  const ArrayView<double, 2> view = *imce::MakeArrayView(
      View<double>(nullptr, 0, MemorySpace::kHost),
      *imce::MakeLayout(Shape(3, 0),
                        imce::LayoutStride<2>{
                            {std::numeric_limits<imce::stride_t>::max(), 0}}));
  EXPECT_EXIT(static_cast<void>(view(2, 0)), testing::KilledBySignal(SIGABRT),
              R"(^IMCE assertion failed: .* at )"
              "[^:\n]*"  // the file name, on this line
              R"(array_view\.h:[0-9]+: a coordinate is outside its extent)"
              "\n$");
}

TEST(ArrayViewDeathTest, ACoordinateOutsideItsExtentAborts) {
  std::array<double, 6> memory = {};
  const ArrayView<double, 2> view =
      *imce::MakeArrayView(View<double>(memory.data(), 6, MemorySpace::kHost),
                           *imce::MakeLayout(Shape(2, 3)));
  EXPECT_EXIT(static_cast<void>(view(0, 3)), testing::KilledBySignal(SIGABRT),
              R"(^IMCE assertion failed: .* at )"
              "[^:\n]*"  // the file name, on this line
              R"(array_view\.h:[0-9]+: a coordinate is outside its extent)"
              "\n$");
}
#endif

}  // namespace
