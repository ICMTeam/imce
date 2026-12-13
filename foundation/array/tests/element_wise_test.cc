// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c9:tests/dense/array_evaluate_test.cc
// Tests of the element-wise operations (CTX-F-ARRAY A1 and A2): the
// parameterised tests run in every memory space of foundation.runtime, the
// results read back through explicit copies and compared exactly with values
// stated by hand (values exact in binary); Assign.CopiesAnUnmovableType runs
// on host memory only. In a CPU-only build the device
// cases check that device work is refused as unavailable; the refusals that
// precede any device work are checked for every space on host memory
// labelled with the space.
#include "imce/foundation/array/element_wise.h"

#include <gtest/gtest.h>

#include <array>
#include <utility>
#include <vector>

#include "array_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::Array;
using imce::ArrayView;
using imce::ErrorCode;
using imce::index_t;
using imce::Layout;
using imce::LayoutLeft;
using imce::LayoutRight;
using imce::LayoutStride;
using imce::MemorySpace;
using imce::Result;
using imce::View;
using imce::internal_array_test::AllSpaces;
using imce::internal_array_test::Placed;
using imce::internal_array_test::Runs;
using imce::internal_array_test::Shape;
using imce::internal_array_test::SpaceSuffix;
using imce::internal_array_test::Storage;

// a(i, j) = 10 i + j on a 2 x 3 left array (offset i + 2j).
std::vector<double> StoredA() { return {0, 10, 1, 11, 2, 12}; }
// b(i, j) = i - j on a 2 x 3 right array (offset 3i + j).
std::vector<double> StoredB() { return {0, -1, -2, 1, 0, -1}; }

// x + 2y.
struct PlusTwice {
  IMCE_HOST_DEVICE double operator()(double x, double y) const {
    return x + (2.0 * y);
  }
};

// x y.
struct Product {
  IMCE_HOST_DEVICE double operator()(double x, double y) const { return x * y; }
};

// A function whose call operator is not const: 3x.
struct NonConstTriple {
  IMCE_HOST_DEVICE double operator()(double x) { return 3.0 * x; }
};

// An element type with a member, for the constraint below.
struct Cell {
  double value;
};

// Whether Transform accepts `F` for a double output and a Cell operand.
template <class F>
concept TransformAccepts = requires(const ArrayView<double, 1>& out, F&& f,
                                    const ArrayView<Cell, 1>& in) {
  imce::Transform(out, std::move(f), in);
};

// Reads the member of a Cell.
struct CellValue {
  IMCE_HOST_DEVICE double operator()(const Cell& cell) const {
    return cell.value;
  }
};

// Whether TransformReduce accepts `F` for a Cell operand.
template <class F>
concept TransformReduceAccepts = requires(F&& f, const ArrayView<Cell, 1>& in) {
  imce::TransformReduce(std::move(f), in);
};

// The constraints are on the calls the operations make, f(elements...): a
// pointer to a data member, which std::invoke would accept, is not callable
// so.
static_assert(TransformAccepts<CellValue>);
static_assert(!TransformAccepts<double Cell::*>);
static_assert(TransformReduceAccepts<CellValue>);
static_assert(!TransformReduceAccepts<double Cell::*>);

// A function pointer is refused: it would carry a host address into device
// work.
using CellFunction = double (*)(const Cell&);
static_assert(!TransformAccepts<CellFunction>);
static_assert(!TransformReduceAccepts<CellFunction>);

// A move-only function object is refused: the work holds copies of it.
struct MoveOnlyCellValue {
  MoveOnlyCellValue() = default;
  MoveOnlyCellValue(const MoveOnlyCellValue&) = delete;
  MoveOnlyCellValue(MoveOnlyCellValue&&) = default;
  MoveOnlyCellValue& operator=(const MoveOnlyCellValue&) = delete;
  MoveOnlyCellValue& operator=(MoveOnlyCellValue&&) = default;
  ~MoveOnlyCellValue() = default;
  IMCE_HOST_DEVICE double operator()(const Cell& cell) const {
    return cell.value;
  }
};
static_assert(!TransformAccepts<MoveOnlyCellValue>);
static_assert(!TransformReduceAccepts<MoveOnlyCellValue>);

// A BufferElement that cannot be assigned: Fill, Transform and Assign,
// which assign elements, refuse it at compile time.
struct Unassignable {
  Unassignable() = default;
  Unassignable(const Unassignable&) = default;
  Unassignable(Unassignable&&) = default;
  Unassignable& operator=(const Unassignable&) = delete;
  Unassignable& operator=(Unassignable&&) = delete;
  ~Unassignable() = default;
  double value;
};
static_assert(imce::BufferElement<Unassignable>);

// Returns an Unassignable.
struct MakeUnassignable {
  IMCE_HOST_DEVICE Unassignable operator()() const { return {}; }
};

template <class T>
concept FillAccepts =
    requires(const ArrayView<T, 1>& out) { imce::Fill(out, T{}); };
template <class T>
concept TransformMakes = requires(const ArrayView<T, 1>& out) {
  imce::Transform(out, MakeUnassignable{});
};
template <class T>
concept AssignAccepts =
    requires(const ArrayView<T, 1>& out, const ArrayView<T, 1>& in) {
      imce::Assign(out, in);
    };
static_assert(FillAccepts<double> && FillAccepts<Cell>);
static_assert(!FillAccepts<Unassignable>);
static_assert(!TransformMakes<Unassignable>);
static_assert(!AssignAccepts<Unassignable>);
static_assert(AssignAccepts<double>);

// A BufferElement that can be copied but not copy-constructed: Fill, whose
// work holds a copy of the value, refuses it.
struct Uncopyable {
  Uncopyable() = default;
  Uncopyable(const Uncopyable&) = delete;
  Uncopyable(Uncopyable&&) = default;
  Uncopyable& operator=(const Uncopyable&) = default;
  Uncopyable& operator=(Uncopyable&&) = default;
  ~Uncopyable() = default;
  double value;
};
static_assert(imce::BufferElement<Uncopyable>);
static_assert(!FillAccepts<Uncopyable>);

// A BufferElement that can be copied and assigned but not moved: Assign
// copies and assigns, so it accepts it (AssignCopiesAnUnmovableType).
// No move assignment is declared, on purpose: a prvalue is then assigned
// by copy, which is the case under test.
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions)
struct Unmovable {
  Unmovable() = default;
  Unmovable(const Unmovable&) = default;
  Unmovable(Unmovable&&) = delete;
  Unmovable& operator=(const Unmovable&) = default;
  ~Unmovable() = default;
  double value;
};
static_assert(imce::BufferElement<Unmovable>);
static_assert(AssignAccepts<Unmovable>);

class InSpace : public testing::TestWithParam<MemorySpace> {};

// In a build without the device, device work is refused once the other
// checks have passed.
TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    return;
  }
  std::array<double, 6> memory = {};
  const ArrayView<double, 2> view = *imce::MakeArrayView(
      View<double>(memory.data(), 6, space), *imce::MakeLayout(Shape(2, 3)));
  EXPECT_EQ(imce::Fill(view, 1.0).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Transform(view, NonConstTriple{}, view).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Sum(view).status().code(), ErrorCode::kUnavailable);
}

TEST_P(InSpace, FillSetsEveryElement) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> array =
      *imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  ASSERT_TRUE(imce::Fill(array.view(), 2.5).ok());
  EXPECT_EQ(Storage(array), std::vector<double>(6, 2.5));
}

TEST_P(InSpace, TransformCombinesOperandsOfDifferentLayouts) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> a = Placed<LayoutLeft>(space, Shape(2, 3), StoredA());
  const Array<double, 2> b = Placed<LayoutRight>(space, Shape(2, 3), StoredB());
  const Array<double, 2> out =
      *imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  ASSERT_TRUE(
      imce::Transform(out.view(), PlusTwice{}, a.view(), b.view()).ok());
  // out(i, j) = 10i + j + 2(i - j) = 12i - j, stored at 3i + j.
  EXPECT_EQ(Storage(out), (std::vector<double>{0, -1, -2, 12, 11, 10}));
  // With no operand, `f` is called with none.
  ASSERT_TRUE(
      imce::Transform(out.view(), [] IMCE_HOST_DEVICE() { return 4.0; }).ok());
  EXPECT_EQ(Storage(out), std::vector<double>(6, 4.0));
}

TEST_P(InSpace, TransformUpdatesItsOutputInPlace) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> a = Placed<LayoutLeft>(space, Shape(2, 3), StoredA());
  ASSERT_TRUE(imce::Transform(a.view(), NonConstTriple{}, a.view()).ok());
  EXPECT_EQ(Storage(a), (std::vector<double>{0, 30, 3, 33, 6, 36}));
}

TEST_P(InSpace, AssignCopiesBetweenLayouts) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> a = Placed<LayoutLeft>(space, Shape(2, 3), StoredA());
  const Array<double, 2> right =
      *imce::CreateArray<double>(space, Shape(2, 3), LayoutRight{});
  ASSERT_TRUE(imce::Assign(right.view(), a.view()).ok());
  EXPECT_EQ(Storage(right), (std::vector<double>{0, 1, 2, 10, 11, 12}));
  // Rank 3: a(i, j, k) = i + 2j + 4k (its left offset), stored right at
  // 4i + 2j + k.
  const Array<double, 3> cube =
      Placed<LayoutLeft>(space, Shape(2, 2, 2), {0, 1, 2, 3, 4, 5, 6, 7});
  const Array<double, 3> cube_right =
      *imce::CreateArray<double>(space, Shape(2, 2, 2), LayoutRight{});
  ASSERT_TRUE(imce::Assign(cube_right.view(), cube.view()).ok());
  EXPECT_EQ(Storage(cube_right), (std::vector<double>{0, 4, 2, 6, 1, 5, 3, 7}));
}

TEST_P(InSpace, AssignConvertsTheElementType) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<int, 1> counts = *imce::CreateArray<int>(space, Shape(3));
  ASSERT_TRUE(imce::Fill(counts.view(), 7).ok());
  const Array<double, 1> out = *imce::CreateArray<double>(space, Shape(3));
  ASSERT_TRUE(imce::Assign(out.view(), counts.view()).ok());
  EXPECT_EQ(Storage(out), (std::vector<double>{7, 7, 7}));
}

TEST(Assign, CopiesAnUnmovableType) {
  std::array<Unmovable, 2> source = {};
  source[0].value = 1.5;
  source[1].value = -2.0;
  std::array<Unmovable, 2> target = {};
  const imce::Layout<1> two = *imce::MakeLayout(Shape(2));
  const ArrayView<Unmovable, 1> in = *imce::MakeArrayView(
      View<Unmovable>(source.data(), 2, MemorySpace::kHost), two);
  const ArrayView<Unmovable, 1> out = *imce::MakeArrayView(
      View<Unmovable>(target.data(), 2, MemorySpace::kHost), two);
  ASSERT_TRUE(imce::Assign(out, in).ok());
  EXPECT_EQ(target[0].value, 1.5);
  EXPECT_EQ(target[1].value, -2.0);
}

TEST_P(InSpace, AStridedViewReachesEveryOtherElement) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 1> array =
      Placed<LayoutLeft>(space, Shape(6), {0, 1, 2, 3, 4, 5});
  const ArrayView<double, 1> even =
      *imce::MakeArrayView(array.view().elements(),
                           *imce::MakeLayout(Shape(3), LayoutStride<1>{{2}}));
  const Result<double> sum = imce::Sum(even);
  ASSERT_TRUE(sum.ok());
  EXPECT_EQ(*sum, 6.0);  // 0 + 2 + 4
  ASSERT_TRUE(imce::Fill(even, -1.0).ok());
  EXPECT_EQ(Storage(array), (std::vector<double>{-1, 1, -1, 3, -1, 5}));
}

TEST_P(InSpace, TransformReduceSumsOverEveryCoordinate) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> a = Placed<LayoutLeft>(space, Shape(2, 3), StoredA());
  const Array<double, 2> b = Placed<LayoutRight>(space, Shape(2, 3), StoredB());
  const Result<double> dot =
      imce::TransformReduce(Product{}, a.view(), b.view());
  ASSERT_TRUE(dot.ok());
  // 0*0 + 1*(-1) + 2*(-2) + 10*1 + 11*0 + 12*(-1) = -7.
  EXPECT_EQ(*dot, -7.0);
  const Result<double> sum = imce::Sum(a.view());
  ASSERT_TRUE(sum.ok());
  EXPECT_EQ(*sum, 36.0);
}

TEST_P(InSpace, OperationsOnNoElementsSucceed) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Array<double, 2> empty = *imce::CreateArray<double>(space, Shape(0, 3));
  EXPECT_TRUE(imce::Fill(empty.view(), 1.0).ok());
  EXPECT_TRUE(imce::Assign(empty.view(), empty.view()).ok());
  const Result<double> sum = imce::Sum(empty.view());
  ASSERT_TRUE(sum.ok());
  EXPECT_EQ(*sum, 0.0);
}

TEST_P(InSpace, OperandsOfOtherExtentsAreAShapeError) {
  // Host memory labelled with the space: the refusal precedes device work.
  const MemorySpace space = GetParam();
  std::array<double, 6> first = {};
  std::array<double, 6> second = {};
  const ArrayView<double, 2> out = *imce::MakeArrayView(
      View<double>(first.data(), 6, space), *imce::MakeLayout(Shape(2, 3)));
  const ArrayView<double, 2> in = *imce::MakeArrayView(
      View<double>(second.data(), 6, space), *imce::MakeLayout(Shape(3, 2)));
  EXPECT_EQ(imce::Assign(out, in).code(), ErrorCode::kShape);
  EXPECT_EQ(imce::TransformReduce(Product{}, out, in).status().code(),
            ErrorCode::kShape);
}

TEST_P(InSpace, AnOperandOverlappingTheOutputOtherwiseIsRefused) {
  const MemorySpace space = GetParam();
  std::array<double, 8> memory = {};
  const View<double> elements(memory.data(), 8, space);
  const Layout<1> four = *imce::MakeLayout(Shape(4));
  const ArrayView<double, 1> low =
      *imce::MakeArrayView(elements.Sub(0, 4), four);
  const ArrayView<double, 1> shifted =
      *imce::MakeArrayView(elements.Sub(1, 4), four);
  EXPECT_EQ(imce::Assign(low, shifted).code(), ErrorCode::kInvalidArgument);
  // The same first element through another mapping (a 2 x 2 left and
  // right view of the same memory).
  const ArrayView<double, 2> left =
      *imce::MakeArrayView(elements.Sub(0, 4), *imce::MakeLayout(Shape(2, 2)));
  const ArrayView<double, 2> right = *imce::MakeArrayView(
      elements.Sub(0, 4), *imce::MakeLayout(Shape(2, 2), LayoutRight{}));
  EXPECT_EQ(imce::Assign(left, right).code(), ErrorCode::kInvalidArgument);
  // Interleaved spans count as overlapping although no element is shared.
  const Layout<1> every_other =
      *imce::MakeLayout(Shape(4), LayoutStride<1>{{2}});
  const ArrayView<double, 1> even =
      *imce::MakeArrayView(elements.Sub(0, 7), every_other);
  const ArrayView<double, 1> odd =
      *imce::MakeArrayView(elements.Sub(1, 7), every_other);
  EXPECT_EQ(imce::Assign(even, odd).code(), ErrorCode::kInvalidArgument);
  // Disjoint memory, and exactly the output's elements, are accepted (on
  // the host; for the device, refused only for want of the device).
  const ArrayView<double, 1> high =
      *imce::MakeArrayView(elements.Sub(4, 4), four);
  // (Host memory labelled device cannot take device work, so the device
  // build checks acceptance on device arrays in the tests above.)
  if (space == MemorySpace::kHost || !Runs(space)) {
    const ErrorCode accepted =
        Runs(space) ? ErrorCode::kOk : ErrorCode::kUnavailable;
    EXPECT_EQ(imce::Assign(low, high).code(), accepted);
    EXPECT_EQ(imce::Assign(low, low).code(), accepted);
  }
}

TEST_P(InSpace, AnOperandInAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  std::array<double, 4> first = {};
  std::array<double, 4> second = {};
  const Layout<1> four = *imce::MakeLayout(Shape(4));
  const ArrayView<double, 1> out =
      *imce::MakeArrayView(View<double>(first.data(), 4, space), four);
  const ArrayView<double, 1> in =
      *imce::MakeArrayView(View<double>(second.data(), 4, other), four);
  EXPECT_EQ(imce::Assign(out, in).code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(imce::TransformReduce(Product{}, out, in).status().code(),
            ErrorCode::kMemoryAccess);
}

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace, testing::ValuesIn(AllSpaces()),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

}  // namespace
