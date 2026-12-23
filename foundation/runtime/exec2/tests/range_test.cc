// SPDX-License-Identifier: Apache-2.0
// Tests of Range (CTX-F-EXEC-2 A1): ranks 1 to 3 only, the size of a box
// and its refusals, and the row-major numbering of its positions. Expected
// values are counted by hand.
#include "imce/foundation/runtime/exec2/range.h"

#include <gtest/gtest.h>

#include <limits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

namespace {

using imce::ErrorCode;
using imce::index_t;
using imce::MultiIndex;
using imce::Range;
using imce::Result;

static_assert(imce::RangeRank<1> && imce::RangeRank<2> && imce::RangeRank<3>);
static_assert(!imce::RangeRank<0> && !imce::RangeRank<4>);

TEST(Range, SizesAreProductsOfExtents) {
  EXPECT_EQ(*Range<1>(7).Size(), 7);
  EXPECT_EQ(*Range<2>(3, 4).Size(), 12);
  EXPECT_EQ(*Range<3>(2, 3, 5).Size(), 30);
  const Range<3> shifted(MultiIndex<3>{{-2, 10, 0}}, MultiIndex<3>{{1, 12, 4}});
  EXPECT_EQ(*shifted.Size(), 3 * 2 * 4);
  EXPECT_EQ(*Range<2>(0, 9).Size(), 0);
  EXPECT_EQ(shifted.lower()[0], -2);
  EXPECT_EQ(shifted.upper()[2], 4);
}

TEST(Range, ReversedAndOverflowingRangesAreRefused) {
  const Range<1> reversed(MultiIndex<1>{{5}}, MultiIndex<1>{{4}});
  EXPECT_EQ(reversed.Size().status().code(), ErrorCode::kInvalidArgument);
  const Range<2> negative(3, -1);
  EXPECT_EQ(negative.Size().status().code(), ErrorCode::kInvalidArgument);
  constexpr index_t kMax = std::numeric_limits<index_t>::max();
  const Range<1> wide(MultiIndex<1>{{-2}}, MultiIndex<1>{{kMax}});
  EXPECT_EQ(wide.Size().status().code(), ErrorCode::kOverflow);
  const Range<1> widest(MultiIndex<1>{{-1}}, MultiIndex<1>{{kMax - 1}});
  EXPECT_EQ(*widest.Size(), kMax);
  const Range<3> product(index_t{1} << 21, index_t{1} << 21, index_t{1} << 21);
  EXPECT_EQ(product.Size().status().code(), ErrorCode::kOverflow);
  // A zero extent makes the box empty whatever the others are, also when
  // their product overflows.
  const index_t big = index_t{1} << 40;
  EXPECT_EQ(*Range<3>(0, big, big).Size(), 0);
  EXPECT_EQ(*Range<3>(big, 0, big).Size(), 0);
  EXPECT_EQ(*Range<3>(big, big, 0).Size(), 0);
  EXPECT_EQ(Range<3>(big, big, 1).Size().status().code(), ErrorCode::kOverflow);
  // A reversed or unrepresentable extent is refused even beside a zero one.
  const Range<2> reversed_beside_zero(MultiIndex<2>{{0, 5}},
                                      MultiIndex<2>{{0, 4}});
  EXPECT_EQ(reversed_beside_zero.Size().status().code(),
            ErrorCode::kInvalidArgument);
  const Range<2> wide_beside_zero(MultiIndex<2>{{0, -2}},
                                  MultiIndex<2>{{0, kMax}});
  EXPECT_EQ(wide_beside_zero.Size().status().code(), ErrorCode::kOverflow);
}

TEST(Range, PositionsAreRowMajor) {
  // [1, 3) x [-1, 2) x [0, 4): position 4 (j k) runs fastest in k.
  const Range<3> range(MultiIndex<3>{{1, -1, 0}}, MultiIndex<3>{{3, 2, 4}});
  index_t position = 0;
  for (index_t i = 1; i < 3; ++i) {
    for (index_t j = -1; j < 2; ++j) {
      for (index_t k = 0; k < 4; ++k) {
        const MultiIndex<3> index = range.Unravel(position);
        EXPECT_EQ(index[0], i) << position;
        EXPECT_EQ(index[1], j) << position;
        EXPECT_EQ(index[2], k) << position;
        ++position;
      }
    }
  }
  EXPECT_EQ(position, *range.Size());
  const Range<1> line(MultiIndex<1>{{-5}}, MultiIndex<1>{{5}});
  EXPECT_EQ(line.Unravel(0)[0], -5);
  EXPECT_EQ(line.Unravel(9)[0], 4);
}

}  // namespace
