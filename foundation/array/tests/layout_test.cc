// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:tests/dense/layout_view_test.cc
// Tests of Extents and Layout (CTX-F-ARRAY A2): out-of-range extents,
// strides and spans, and layouts that map two coordinates to one element,
// are refused with a Status. The expected strides and offsets are stated by
// hand from the definitions of the left and right layouts.
#include "imce/foundation/array/layout.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <span>

#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

namespace {

using imce::ErrorCode;
using imce::extent_t;
using imce::Extents;
using imce::index_t;
using imce::Layout;
using imce::LayoutKind;
using imce::LayoutRight;
using imce::LayoutStride;
using imce::Result;
using imce::stride_t;

constexpr extent_t kLargest = std::numeric_limits<extent_t>::max();

template <imce::rank_t Rank>
Extents<Rank> Valid(std::array<extent_t, Rank> values) {
  Result<Extents<Rank>> extents =
      imce::MakeExtents<Rank>(std::span<const extent_t, Rank>(values));
  EXPECT_TRUE(extents.ok());
  return *extents;
}

TEST(Extents, HoldTheExtentsAndTheirProduct) {
  const Result<Extents<3>> extents = imce::MakeExtents(2, 3, 4);
  ASSERT_TRUE(extents.ok());
  EXPECT_EQ(extents->rank(), 3U);
  EXPECT_EQ(extents->extent(0), 2);
  EXPECT_EQ(extents->extent(1), 3);
  EXPECT_EQ(extents->extent(2), 4);
  EXPECT_EQ(extents->size(), 24);
  EXPECT_EQ(imce::MakeExtents(0, 5)->size(), 0);
  EXPECT_EQ(Extents<1>().size(), 0);
  EXPECT_EQ(Extents<1>().extent(0), 0);
}

TEST(Extents, TheRankOfASpanIsDeduced) {
  const std::array<extent_t, 2> values = {4, 5};
  const Result<Extents<2>> extents =
      imce::MakeExtents(std::span<const extent_t, 2>(values));
  ASSERT_TRUE(extents.ok());
  EXPECT_EQ(extents->size(), 20);
}

TEST(Extents, ANegativeExtentIsAShapeError) {
  EXPECT_EQ(imce::MakeExtents(2, -1).status().code(), ErrorCode::kShape);
  const std::array<extent_t, 1> negative = {-3};
  EXPECT_EQ(imce::MakeExtents<1>(negative).status().code(), ErrorCode::kShape);
}

TEST(Extents, AProductBeyondTheIndexRangeIsAnOverflow) {
  EXPECT_EQ(imce::MakeExtents(kLargest, 2).status().code(),
            ErrorCode::kOverflow);
  // The nonzero extents are bounded even when another extent is 0.
  EXPECT_EQ(imce::MakeExtents(0, kLargest, 2).status().code(),
            ErrorCode::kOverflow);
  EXPECT_TRUE(imce::MakeExtents(kLargest, 1).ok());
  // A value that does not fit extent_t.
  EXPECT_EQ(imce::MakeExtents(std::numeric_limits<std::uint64_t>::max())
                .status()
                .code(),
            ErrorCode::kOverflow);
}

TEST(Extents, CompareEqualExactlyWhenEveryExtentIs) {
  EXPECT_TRUE(Valid<2>({2, 3}) == Valid<2>({2, 3}));
  EXPECT_FALSE(Valid<2>({2, 3}) == Valid<2>({3, 2}));
}

TEST(Layout, LeftStridesGrowFromTheFirstDimension) {
  const Result<Layout<3>> layout = imce::MakeLayout(Valid<3>({2, 3, 4}));
  ASSERT_TRUE(layout.ok());
  EXPECT_EQ(layout->kind(), LayoutKind::kLeft);
  EXPECT_EQ(layout->stride(0), 1);
  EXPECT_EQ(layout->stride(1), 2);
  EXPECT_EQ(layout->stride(2), 6);
  EXPECT_EQ(layout->required_span(), 24);
  EXPECT_TRUE(layout->exhaustive());
}

TEST(Layout, RightStridesGrowFromTheLastDimension) {
  const Result<Layout<3>> layout =
      imce::MakeLayout(Valid<3>({2, 3, 4}), LayoutRight{});
  ASSERT_TRUE(layout.ok());
  EXPECT_EQ(layout->kind(), LayoutKind::kRight);
  EXPECT_EQ(layout->stride(0), 12);
  EXPECT_EQ(layout->stride(1), 4);
  EXPECT_EQ(layout->stride(2), 1);
  EXPECT_EQ(layout->required_span(), 24);
}

TEST(Layout, OffsetsFollowTheStrides) {
  const Layout<2> left = *imce::MakeLayout(Valid<2>({2, 3}));
  const Layout<2> right = *imce::MakeLayout(Valid<2>({2, 3}), LayoutRight{});
  const std::array<index_t, 2> coordinates = {1, 2};
  EXPECT_EQ(*left.Offset(coordinates), 5);   // 1 + 2 * 2
  EXPECT_EQ(*right.Offset(coordinates), 5);  // 1 * 3 + 2
  const std::array<index_t, 2> other = {1, 0};
  EXPECT_EQ(*left.Offset(other), 1);
  EXPECT_EQ(*right.Offset(other), 3);
  // Numbered with the first index fastest, element 3 is (1, 1).
  EXPECT_EQ(left.OffsetOfLinear(3), 3);   // 1 + 2
  EXPECT_EQ(right.OffsetOfLinear(3), 4);  // 3 + 1
  EXPECT_EQ(right.OffsetOfLinear(4), 2);  // (0, 2)
}

TEST(Layout, ACoordinateOutsideItsExtentIsAnIndexError) {
  const Layout<2> left = *imce::MakeLayout(Valid<2>({2, 3}));
  const std::array<index_t, 2> beyond = {2, 0};
  const std::array<index_t, 2> negative = {0, -1};
  EXPECT_EQ(left.Offset(beyond).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(left.Offset(negative).status().code(), ErrorCode::kIndex);
}

TEST(Layout, GivenStridesSpanTheLargestOffset) {
  const Result<Layout<1>> layout =
      imce::MakeLayout(Valid<1>({3}), LayoutStride<1>{{2}});
  ASSERT_TRUE(layout.ok());
  EXPECT_EQ(layout->kind(), LayoutKind::kStride);
  EXPECT_EQ(layout->required_span(), 5);  // offsets 0, 2, 4
  EXPECT_FALSE(layout->exhaustive());
  // Unique although the dimensions interleave: offsets 0, 3, 2, 5.
  const Result<Layout<2>> interleaved =
      imce::MakeLayout(Valid<2>({2, 2}), LayoutStride<2>{{3, 2}});
  ASSERT_TRUE(interleaved.ok());
  EXPECT_EQ(interleaved->required_span(), 6);
  // A stride of a dimension of extent 1 is never used, so 0 is allowed.
  EXPECT_TRUE(imce::MakeLayout(Valid<2>({1, 3}), LayoutStride<2>{{0, 1}}).ok());
  // No elements: span 0, whatever the strides (no offset is computed).
  EXPECT_EQ(imce::MakeLayout(Valid<2>({0, 3}), LayoutStride<2>{{0, kLargest}})
                ->required_span(),
            0);
  // No elements: span 0.
  EXPECT_EQ(imce::MakeLayout(Valid<2>({0, 3}), LayoutStride<2>{{5, 7}})
                ->required_span(),
            0);
}

TEST(Layout, ANegativeStrideIsAnInvalidArgument) {
  EXPECT_EQ(imce::MakeLayout(Valid<2>({2, 2}), LayoutStride<2>{{1, -2}})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(Layout, ALayoutMappingTwoCoordinatesToOneElementIsRefused) {
  // (0, 1) and (1, 0) share offset 1.
  EXPECT_EQ(imce::MakeLayout(Valid<2>({2, 2}), LayoutStride<2>{{1, 1}})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  // A zero stride along an extent of 2.
  EXPECT_EQ(
      imce::MakeLayout(Valid<1>({2}), LayoutStride<1>{{0}}).status().code(),
      ErrorCode::kInvalidArgument);
  // Extents {3, 2} with strides {2, 3} give the offsets 0, 2, 4, 3, 5, 7:
  // unique, but outside the sufficient test of layout.h, so refused too.
  EXPECT_EQ(imce::MakeLayout(Valid<2>({3, 2}), LayoutStride<2>{{2, 3}})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(Layout, ASpanBeyondTheIndexRangeIsAnOverflow) {
  EXPECT_EQ(imce::MakeLayout(Valid<1>({2}), LayoutStride<1>{{kLargest}})
                .status()
                .code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(
      imce::MakeLayout(Valid<2>({3, 2}), LayoutStride<2>{{kLargest / 2, 1}})
          .status()
          .code(),
      ErrorCode::kOverflow);
  // The largest span that fits: offsets 0 and kLargest - 1.
  EXPECT_EQ(imce::MakeLayout(Valid<1>({2}), LayoutStride<1>{{kLargest - 1}})
                ->required_span(),
            kLargest);
}

TEST(Layout, SameMappingComparesTheStridesThatAreUsed) {
  const Layout<2> row = *imce::MakeLayout(Valid<2>({1, 3}));
  const Layout<2> row_right =
      *imce::MakeLayout(Valid<2>({1, 3}), LayoutRight{});
  EXPECT_TRUE(row.SameMapping(row_right));  // strides {1, 1} and {3, 1}
  const Layout<2> left = *imce::MakeLayout(Valid<2>({2, 3}));
  const Layout<2> right = *imce::MakeLayout(Valid<2>({2, 3}), LayoutRight{});
  EXPECT_FALSE(left.SameMapping(right));
  EXPECT_TRUE(left.SameMapping(
      *imce::MakeLayout(Valid<2>({2, 3}), LayoutStride<2>{{1, 2}})));
  EXPECT_FALSE(left.SameMapping(*imce::MakeLayout(Valid<2>({3, 2}))));
}

}  // namespace
