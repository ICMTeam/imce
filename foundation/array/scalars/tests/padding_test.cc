// SPDX-License-Identifier: Apache-2.0
// Tests of the padding maps (CTX-F-SCALARS A1, wrap, edge, reflect and
// symmetric padding). The references are independent of the folding in
// padding.h: the examples of numpy.pad's documentation, the values of
// MdeCpp's indexing test (FoldOne in tests/generic/unit_test_indexing.cc at
// the pin of docs/references.lock), and the periodic definitions below
// (reduce modulo the period of the mirrored pair, then mirror), evaluated
// in Python with unbounded integers for the extreme coordinates.
#include "imce/foundation/array/scalars/padding.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::Array;
using imce::ArrayView;
using imce::ErrorCode;
using imce::extent_t;
using imce::index_t;
using imce::MemorySpace;
using imce::PaddedView;
using imce::Padding;
using imce::Result;

constexpr std::array<Padding, 4> kPaddings = {
    Padding::kWrap, Padding::kEdge, Padding::kReflect, Padding::kSymmetric};

// The non-negative remainder of i modulo m > 0, for |i| far from the limits.
index_t Modulo(index_t i, index_t m) { return ((i % m) + m) % m; }

// numpy.pad's padded array by its periodic definitions.
index_t Periodic(Padding padding, index_t i, extent_t n) {
  switch (padding) {
    case Padding::kWrap:
      return Modulo(i, n);
    case Padding::kEdge:
      if (i < 0) {
        return 0;
      }
      return i > n - 1 ? n - 1 : i;
    case Padding::kReflect: {
      if (n == 1) {
        return 0;
      }
      const index_t k = Modulo(i, 2 * (n - 1));
      return k < n ? k : (2 * (n - 1)) - k;
    }
    case Padding::kSymmetric: {
      const index_t k = Modulo(i, 2 * n);
      return k < n ? k : (2 * n) - 1 - k;
    }
  }
  return -1;
}

// A host array holding 1, 2, ..., n.
Array<double, 1> Counting(extent_t n) {
  Result<Array<double, 1>> array =
      imce::CreateArray<double>(MemorySpace::kHost, *imce::MakeExtents(n));
  EXPECT_TRUE(array.ok());
  for (index_t i = 0; i < n; ++i) {
    (*array->HostView())(i) = static_cast<double>(i + 1);
  }
  return std::move(array).value();
}

TEST(Padding, MatchesTheExamplesOfNumpyPad) {
  // np.pad([1, 2, 3, 4, 5], (2, 3), mode) for each mode: coordinates -2 to
  // 7 of the padded view.
  const Array<double, 1> a = Counting(5);
  const std::array<std::array<double, 10>, 4> expected = {{
      {4, 5, 1, 2, 3, 4, 5, 1, 2, 3},  // wrap
      {1, 1, 1, 2, 3, 4, 5, 5, 5, 5},  // edge
      {3, 2, 1, 2, 3, 4, 5, 4, 3, 2},  // reflect
      {2, 1, 1, 2, 3, 4, 5, 5, 4, 3},  // symmetric
  }};
  for (std::size_t m = 0; m < kPaddings.size(); ++m) {
    const Result<PaddedView<double, 1>> padded = imce::MakePaddedView(
        *a.HostView(), std::array<Padding, 1>{kPaddings[m]});
    ASSERT_TRUE(padded.ok());
    for (index_t i = -2; i < 8; ++i) {
      EXPECT_EQ((*padded)(i), expected[m][static_cast<std::size_t>(i + 2)])
          << m << " " << i;
    }
  }
}

TEST(Padding, MatchesMdeCppForThreeElements) {
  EXPECT_EQ(imce::FoldIndex(Padding::kWrap, -1, 3), 2);
  EXPECT_EQ(imce::FoldIndex(Padding::kWrap, 3, 3), 0);
  EXPECT_EQ(imce::FoldIndex(Padding::kWrap, 4, 3), 1);
  EXPECT_EQ(imce::FoldIndex(Padding::kEdge, -1, 3), 0);
  EXPECT_EQ(imce::FoldIndex(Padding::kEdge, 4, 3), 2);
  EXPECT_EQ(imce::FoldIndex(Padding::kReflect, -1, 3), 1);
  EXPECT_EQ(imce::FoldIndex(Padding::kReflect, 3, 3), 1);
  EXPECT_EQ(imce::FoldIndex(Padding::kReflect, 4, 3), 0);
  EXPECT_EQ(imce::FoldIndex(Padding::kSymmetric, -1, 3), 0);
  EXPECT_EQ(imce::FoldIndex(Padding::kSymmetric, 3, 3), 2);
  EXPECT_EQ(imce::FoldIndex(Padding::kSymmetric, 4, 3), 1);
}

TEST(Padding, AgreesWithThePeriodicDefinitions) {
  // Every extent from 1 to 7 and coordinates far beyond one period on both
  // sides, so the copies alternate many times.
  for (const Padding padding : kPaddings) {
    for (extent_t n = 1; n <= 7; ++n) {
      for (index_t i = -60; i <= 60; ++i) {
        const index_t folded = imce::FoldIndex(padding, i, n);
        EXPECT_EQ(folded, Periodic(padding, i, n))
            << static_cast<int>(padding) << " " << n << " " << i;
        EXPECT_EQ(*imce::PadIndex(padding, i, n), folded);
        if (i >= 0 && i < n) {
          EXPECT_EQ(folded, i);  // a coordinate inside is its own image
        }
      }
    }
  }
}

TEST(Padding, IsExactAtTheLimitsOfIndex) {
  constexpr index_t kLowest = std::numeric_limits<index_t>::min();
  constexpr index_t kHighest = std::numeric_limits<index_t>::max();
  // {n, i, wrap, edge, reflect, symmetric}, from the periodic definitions
  // in Python with unbounded integers.
  constexpr std::array<std::array<index_t, 6>, 8> kCases = {{
      {1, kLowest, 0, 0, 0, 0},
      {1, kHighest, 0, 0, 0, 0},
      {2, kLowest, 0, 0, 0, 0},
      {2, kHighest, 1, 1, 1, 0},
      {3, kLowest, 1, 0, 0, 1},
      {3, kHighest, 1, 2, 1, 1},
      {7, kLowest, 6, 0, 4, 6},
      {7, kHighest, 0, 6, 5, 6},
  }};
  for (const std::array<index_t, 6>& c : kCases) {
    for (std::size_t m = 0; m < kPaddings.size(); ++m) {
      EXPECT_EQ(imce::FoldIndex(kPaddings[m], c[1], c[0]), c[2 + m])
          << c[0] << " " << c[1] << " " << m;
    }
  }
  // The largest extent: an inside coordinate is its own image.
  EXPECT_EQ(imce::FoldIndex(Padding::kSymmetric, kHighest - 1, kHighest),
            kHighest - 1);
  EXPECT_EQ(imce::FoldIndex(Padding::kReflect, -1, kHighest), 1);
  EXPECT_EQ(imce::FoldIndex(Padding::kSymmetric, -1, kHighest), 0);
}

TEST(Padding, PadIndexRefusesNoElementsAndUnknownPaddings) {
  EXPECT_EQ(imce::PadIndex(Padding::kWrap, 0, 0).status().code(),
            ErrorCode::kShape);
  EXPECT_EQ(imce::PadIndex(Padding::kEdge, 3, -2).status().code(),
            ErrorCode::kShape);
  EXPECT_EQ(imce::PadIndex(static_cast<Padding>(imce::kPaddingCount), 0, 3)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(PaddedView, FoldsEachDimensionWithItsPadding) {
  // A right 2 x 3 array holding a(i, j) = 10i + j, wrapped in dimension 0
  // and reflected in dimension 1.
  Result<Array<double, 2>> array = imce::CreateArray<double>(
      MemorySpace::kHost, *imce::MakeExtents(2, 3), imce::LayoutRight{});
  ASSERT_TRUE(array.ok());
  const ArrayView<double, 2> view = *array->HostView();
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      view(i, j) = static_cast<double>((10 * i) + j);
    }
  }
  const Result<PaddedView<double, 2>> padded = imce::MakePaddedView(
      view, std::array<Padding, 2>{Padding::kWrap, Padding::kReflect});
  ASSERT_TRUE(padded.ok());
  EXPECT_EQ(padded->padding(0), Padding::kWrap);
  EXPECT_EQ(padded->padding(1), Padding::kReflect);
  EXPECT_EQ(padded->view().data(), view.data());
  // i = -1 wraps to 1, i = 2 to 0; j = -1 reflects to 1, j = 3 to 1,
  // j = 4 to 0.
  EXPECT_EQ((*padded)(-1, -1), 11.0);
  EXPECT_EQ((*padded)(2, 3), 1.0);
  EXPECT_EQ((*padded)(1, 4), 10.0);
  EXPECT_EQ((*padded)(0, 2), 2.0);
  for (index_t i = -5; i <= 5; ++i) {
    for (index_t j = -7; j <= 7; ++j) {
      EXPECT_EQ((*padded)(i, j), view(Periodic(Padding::kWrap, i, 2),
                                      Periodic(Padding::kReflect, j, 3)));
    }
  }
  // It reads, never writes.
  static_assert(std::is_same_v<decltype((*padded)(0, 0)), const double&>);
}

TEST(PaddedView, RefusesAViewWithoutElementsAndUnknownPaddings) {
  const Array<double, 2> empty =
      *imce::CreateArray<double>(MemorySpace::kHost, *imce::MakeExtents(0, 3));
  EXPECT_EQ(imce::MakePaddedView(
                *empty.HostView(),
                std::array<Padding, 2>{Padding::kWrap, Padding::kWrap})
                .status()
                .code(),
            ErrorCode::kShape);
  const Array<double, 1> a = Counting(3);
  const imce::ReadOnlyArrayView<double, 1> read = *a.HostView();
  EXPECT_EQ(
      imce::MakePaddedView(read, std::array<Padding, 1>{static_cast<Padding>(
                                     imce::kPaddingCount)})
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
}

}  // namespace
