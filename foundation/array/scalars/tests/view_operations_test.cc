// SPDX-License-Identifier: Apache-2.0
// Tests of Slice, Permute and Reshape (CTX-F-SCALARS A1, rank-reducing
// slices, permutation and reshape). The arrays hold v(i, j, k) =
// 100i + 10j + k, so every element names its own coordinates, and each
// expected element is the coordinate the definition of the operation maps
// it to, stated by hand.
#include "imce/foundation/array/scalars/view_operations.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <limits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::Array;
using imce::ArrayView;
using imce::ErrorCode;
using imce::index_t;
using imce::LayoutLeft;
using imce::LayoutRight;
using imce::MemorySpace;
using imce::rank_t;
using imce::ReadOnlyArrayView;
using imce::Result;

double V(index_t i, index_t j, index_t k) {
  return static_cast<double>((100 * i) + (10 * j) + k);
}

// A 2 x 3 x 4 host array in the layout `Kind` holding V.
template <class Kind>
Array<double, 3> Cube() {
  Result<Array<double, 3>> array = imce::CreateArray<double>(
      MemorySpace::kHost, *imce::MakeExtents(2, 3, 4), Kind{});
  EXPECT_TRUE(array.ok());
  const ArrayView<double, 3> view = *array->HostView();
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      for (index_t k = 0; k < 4; ++k) {
        view(i, j, k) = V(i, j, k);
      }
    }
  }
  return std::move(array).value();
}

template <class Kind>
class EachLayout : public ::testing::Test {};
using Kinds = ::testing::Types<LayoutLeft, LayoutRight>;
TYPED_TEST_SUITE(EachLayout, Kinds);

TYPED_TEST(EachLayout, ASliceFixesOneDimension) {
  const Array<double, 3> cube = Cube<TypeParam>();
  const ArrayView<double, 3> view = *cube.HostView();
  // Dimension 0 at 1: s(j, k) = v(1, j, k).
  const Result<ArrayView<double, 2>> first = imce::Slice(view, 0, 1);
  ASSERT_TRUE(first.ok());
  EXPECT_EQ(first->extent(0), 3);
  EXPECT_EQ(first->extent(1), 4);
  // Dimension 1 at 2: s(i, k) = v(i, 2, k).
  const Result<ArrayView<double, 2>> middle = imce::Slice(view, 1, 2);
  ASSERT_TRUE(middle.ok());
  EXPECT_EQ(middle->extent(0), 2);
  EXPECT_EQ(middle->extent(1), 4);
  // Dimension 2 at 3: s(i, j) = v(i, j, 3).
  const Result<ArrayView<double, 2>> last = imce::Slice(view, 2, 3);
  ASSERT_TRUE(last.ok());
  EXPECT_EQ(last->extent(0), 2);
  EXPECT_EQ(last->extent(1), 3);
  for (index_t a = 0; a < 4; ++a) {
    for (index_t b = 0; b < 4; ++b) {
      if (a < 3) {
        EXPECT_EQ((*first)(a, b), V(1, a, b));
      }
      if (a < 2) {
        EXPECT_EQ((*middle)(a, b), V(a, 2, b));
      }
      if (a < 2 && b < 3) {
        EXPECT_EQ((*last)(a, b), V(a, b, 3));
      }
    }
  }
  // Down to rank 1: r(k) = v(1, 0, k), and a write lands in the array.
  const Result<ArrayView<double, 1>> line = imce::Slice(*first, 0, 0);
  ASSERT_TRUE(line.ok());
  EXPECT_EQ(line->extent(0), 4);
  for (index_t k = 0; k < 4; ++k) {
    EXPECT_EQ((*line)(k), V(1, 0, k));
  }
  (*line)(2) = -5.0;
  EXPECT_EQ(view(1, 0, 2), -5.0);
  // Fill through a slice sets exactly its elements.
  ASSERT_TRUE(imce::Fill(*middle, 7.0).ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      for (index_t k = 0; k < 4; ++k) {
        if (j == 2) {
          EXPECT_EQ(view(i, j, k), 7.0);
        } else if (i == 1 && j == 0 && k == 2) {
          EXPECT_EQ(view(i, j, k), -5.0);  // the write through `line`
        } else {
          EXPECT_EQ(view(i, j, k), V(i, j, k));
        }
      }
    }
  }
}

TEST(Slice, RefusesADimensionOrIndexOutside) {
  const Array<double, 3> cube = Cube<LayoutLeft>();
  const ArrayView<double, 3> view = *cube.HostView();
  EXPECT_EQ(imce::Slice(view, 3, 0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::Slice(view, 0, -1).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(imce::Slice(view, 0, 2).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(imce::Slice(view, 2, 4).status().code(), ErrorCode::kIndex);
  // A dimension of extent 0 has no slice; another one's slice is empty.
  const Array<double, 2> empty =
      *imce::CreateArray<double>(MemorySpace::kHost, *imce::MakeExtents(0, 3));
  EXPECT_EQ(imce::Slice(*empty.HostView(), 0, 0).status().code(),
            ErrorCode::kIndex);
  const Result<ArrayView<double, 1>> none =
      imce::Slice(*empty.HostView(), 1, 2);
  ASSERT_TRUE(none.ok());
  EXPECT_EQ(none->size(), 0);
  EXPECT_EQ(none->data(), nullptr);
}

TEST(Slice, OfAViewWithoutElementsFormsNoOffset) {
  // A layout without elements accepts any non-negative strides, so index
  // times stride (2 x the largest stride) would not fit (signed overflow):
  // the slice must be empty without forming it.
  constexpr imce::stride_t kLargest =
      std::numeric_limits<imce::stride_t>::max();
  const Result<ArrayView<double, 2>> empty = imce::MakeArrayView(
      imce::View<double>(nullptr, 0, MemorySpace::kHost),
      *imce::MakeLayout(*imce::MakeExtents(0, 3),
                        imce::LayoutStride<2>{{0, kLargest}}));
  ASSERT_TRUE(empty.ok());
  const Result<ArrayView<double, 1>> slice = imce::Slice(*empty, 1, 2);
  ASSERT_TRUE(slice.ok());
  EXPECT_EQ(slice->size(), 0);
  EXPECT_EQ(slice->data(), nullptr);
  const ReadOnlyArrayView<double, 2> read = *empty;
  const Result<ReadOnlyArrayView<double, 1>> read_slice =
      imce::Slice(read, 1, 2);
  ASSERT_TRUE(read_slice.ok());
  EXPECT_EQ(read_slice->size(), 0);
  EXPECT_EQ(read_slice->data(), nullptr);
}

TYPED_TEST(EachLayout, PermuteReordersTheDimensions) {
  const Array<double, 3> cube = Cube<TypeParam>();
  const ArrayView<double, 3> view = *cube.HostView();
  // Order {2, 0, 1}: p(a, b, c) = v(b, c, a), extents {4, 2, 3}.
  const std::array<rank_t, 3> order = {2, 0, 1};
  const Result<ArrayView<double, 3>> p = imce::Permute(view, order);
  ASSERT_TRUE(p.ok());
  EXPECT_EQ(p->extent(0), 4);
  EXPECT_EQ(p->extent(1), 2);
  EXPECT_EQ(p->extent(2), 3);
  for (index_t a = 0; a < 4; ++a) {
    for (index_t b = 0; b < 2; ++b) {
      for (index_t c = 0; c < 3; ++c) {
        EXPECT_EQ((*p)(a, b, c), V(b, c, a));
      }
    }
  }
  // The identity keeps every element; a write through p lands in v.
  const Result<ArrayView<double, 3>> same =
      imce::Permute(view, std::array<rank_t, 3>{0, 1, 2});
  ASSERT_TRUE(same.ok());
  EXPECT_TRUE(same->layout().SameMapping(view.layout()));
  (*p)(3, 1, 2) = -1.0;
  EXPECT_EQ(view(1, 2, 3), -1.0);
}

TEST(Permute, TransposesARank2View) {
  const Array<double, 3> cube = Cube<LayoutRight>();
  const ArrayView<double, 2> plane = *imce::Slice(*cube.HostView(), 0, 1);
  const Result<ArrayView<double, 2>> t =
      imce::Permute(plane, std::array<rank_t, 2>{1, 0});
  ASSERT_TRUE(t.ok());
  for (index_t j = 0; j < 3; ++j) {
    for (index_t k = 0; k < 4; ++k) {
      EXPECT_EQ((*t)(k, j), V(1, j, k));
    }
  }
}

TEST(Permute, RefusesAnOrderThatIsNotAPermutation) {
  const Array<double, 3> cube = Cube<LayoutLeft>();
  const ArrayView<double, 3> view = *cube.HostView();
  EXPECT_EQ(imce::Permute(view, std::array<rank_t, 3>{0, 0, 1}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::Permute(view, std::array<rank_t, 3>{0, 1, 3}).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Reshape, LeftKeepsTheNumberingWithTheFirstIndexFastest) {
  const Array<double, 3> cube = Cube<LayoutLeft>();
  const ArrayView<double, 3> view = *cube.HostView();
  // Extents {6, 4}: r(a, k) with a = i + 2j is v(i, j, k).
  const Result<ArrayView<double, 2>> r =
      imce::Reshape(view, *imce::MakeExtents(6, 4));
  ASSERT_TRUE(r.ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      for (index_t k = 0; k < 4; ++k) {
        EXPECT_EQ((*r)(i + (2 * j), k), V(i, j, k));
      }
    }
  }
  // To rank 1 and back to rank 3: the number k of each element is kept.
  const Result<ArrayView<double, 1>> line =
      imce::Reshape(view, *imce::MakeExtents(24), LayoutLeft{});
  ASSERT_TRUE(line.ok());
  for (index_t n = 0; n < 24; ++n) {
    EXPECT_EQ((*line)(n), view.AtLinear(n));
  }
  const Result<ArrayView<double, 3>> back =
      imce::Reshape(*line, *imce::MakeExtents(4, 3, 2));
  ASSERT_TRUE(back.ok());
  // n = a + 4b + 12c, and n = i + 2j + 6k.
  EXPECT_EQ((*back)(1, 2, 1), view.AtLinear(1 + 8 + 12));
  EXPECT_EQ(view.AtLinear(21), V(1, 1, 3));
}

TEST(Reshape, RightKeepsTheNumberingWithTheLastIndexFastest) {
  const Array<double, 3> cube = Cube<LayoutRight>();
  const ArrayView<double, 3> view = *cube.HostView();
  // Extents {2, 12}: r(i, b) with b = 4j + k is v(i, j, k).
  const Result<ArrayView<double, 2>> r =
      imce::Reshape(view, *imce::MakeExtents(2, 12), LayoutRight{});
  ASSERT_TRUE(r.ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      for (index_t k = 0; k < 4; ++k) {
        EXPECT_EQ((*r)(i, (4 * j) + k), V(i, j, k));
      }
    }
  }
}

TEST(Reshape, RefusesAnotherSizeOrAViewNotContiguousInItsOrder) {
  const Array<double, 3> left = Cube<LayoutLeft>();
  const Array<double, 3> right = Cube<LayoutRight>();
  EXPECT_EQ(
      imce::Reshape(*left.HostView(), *imce::MakeExtents(5, 5)).status().code(),
      ErrorCode::kShape);
  // The orders differ.
  EXPECT_EQ(imce::Reshape(*right.HostView(), *imce::MakeExtents(6, 4))
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      imce::Reshape(*left.HostView(), *imce::MakeExtents(6, 4), LayoutRight{})
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
  // A permuted view and a subview do not number their elements
  // contiguously.
  const ArrayView<double, 3> permuted =
      *imce::Permute(*left.HostView(), std::array<rank_t, 3>{1, 0, 2});
  EXPECT_EQ(imce::Reshape(permuted, *imce::MakeExtents(24)).status().code(),
            ErrorCode::kInvalidArgument);
  const std::array<index_t, 3> origin = {0, 0, 0};
  const ArrayView<double, 3> part =
      *imce::Subview(*left.HostView(), origin, *imce::MakeExtents(2, 2, 4));
  EXPECT_EQ(imce::Reshape(part, *imce::MakeExtents(16)).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Reshape, AcceptsAContiguousSliceAndEmptyViews) {
  // The slice of the last dimension of a left array is the left 2 x 3
  // array at offset 6k.
  const Array<double, 3> left = Cube<LayoutLeft>();
  const ArrayView<double, 2> slice = *imce::Slice(*left.HostView(), 2, 1);
  const Result<ArrayView<double, 1>> flat =
      imce::Reshape(slice, *imce::MakeExtents(6));
  ASSERT_TRUE(flat.ok());
  for (index_t n = 0; n < 6; ++n) {
    EXPECT_EQ((*flat)(n), V(n % 2, n / 2, 1));
  }
  // A dimension of extent 1 may have any stride: extents {3, 1, 4} with
  // strides {1, 100, 3} map coordinates as the left layout {1, 3, 3}.
  std::array<double, 12> memory{};
  for (index_t n = 0; n < 12; ++n) {
    memory[static_cast<std::size_t>(n)] = static_cast<double>(n);
  }
  const ArrayView<double, 3> spaced = *imce::MakeArrayView(
      imce::View<double>(memory.data(), 12, MemorySpace::kHost),
      *imce::MakeLayout(*imce::MakeExtents(3, 1, 4),
                        imce::LayoutStride<3>{{1, 100, 3}}));
  const Result<ArrayView<double, 1>> spaced_flat =
      imce::Reshape(spaced, *imce::MakeExtents(12));
  ASSERT_TRUE(spaced_flat.ok());
  for (index_t n = 0; n < 12; ++n) {
    EXPECT_EQ((*spaced_flat)(n), static_cast<double>(n));
  }
  const Array<double, 2> empty =
      *imce::CreateArray<double>(MemorySpace::kHost, *imce::MakeExtents(0, 3));
  const Result<ArrayView<double, 2>> swapped =
      imce::Reshape(*empty.HostView(), *imce::MakeExtents(3, 0));
  ASSERT_TRUE(swapped.ok());
  EXPECT_EQ(swapped->size(), 0);
}

TEST(Reshape, RightRefusesAndAcceptsAsLeftDoes) {
  const Array<double, 3> right = Cube<LayoutRight>();
  const ArrayView<double, 3> view = *right.HostView();
  EXPECT_EQ(imce::Reshape(view, *imce::MakeExtents(5, 5), LayoutRight{})
                .status()
                .code(),
            ErrorCode::kShape);
  // A permuted view and a subview do not number their elements
  // contiguously with the last index fastest.
  const ArrayView<double, 3> permuted =
      *imce::Permute(view, std::array<rank_t, 3>{1, 0, 2});
  EXPECT_EQ(imce::Reshape(permuted, *imce::MakeExtents(24), LayoutRight{})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  const std::array<index_t, 3> origin = {0, 0, 0};
  const ArrayView<double, 3> part =
      *imce::Subview(view, origin, *imce::MakeExtents(2, 3, 2));
  EXPECT_EQ(imce::Reshape(part, *imce::MakeExtents(12), LayoutRight{})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  // The slice of the first dimension of a right array is the right 3 x 4
  // array at offset 12i: b = 4j + k.
  const ArrayView<double, 2> slice = *imce::Slice(view, 0, 1);
  const Result<ArrayView<double, 1>> flat =
      imce::Reshape(slice, *imce::MakeExtents(12), LayoutRight{});
  ASSERT_TRUE(flat.ok());
  for (index_t b = 0; b < 12; ++b) {
    EXPECT_EQ((*flat)(b), V(1, b / 4, b % 4));
  }
  // Extents {4, 1, 3} with strides {3, 100, 1} map coordinates as the
  // right layout {3, 3, 1}: the stride of the extent-1 dimension is free.
  std::array<double, 12> memory{};
  for (index_t n = 0; n < 12; ++n) {
    memory[static_cast<std::size_t>(n)] = static_cast<double>(n);
  }
  const ArrayView<double, 3> spaced = *imce::MakeArrayView(
      imce::View<double>(memory.data(), 12, MemorySpace::kHost),
      *imce::MakeLayout(*imce::MakeExtents(4, 1, 3),
                        imce::LayoutStride<3>{{3, 100, 1}}));
  const Result<ArrayView<double, 2>> spaced_flat =
      imce::Reshape(spaced, *imce::MakeExtents(2, 6), LayoutRight{});
  ASSERT_TRUE(spaced_flat.ok());
  for (index_t a = 0; a < 2; ++a) {
    for (index_t b = 0; b < 6; ++b) {
      EXPECT_EQ((*spaced_flat)(a, b), static_cast<double>((6 * a) + b));
    }
  }
  // A view without elements.
  const Array<double, 2> empty = *imce::CreateArray<double>(
      MemorySpace::kHost, *imce::MakeExtents(0, 3), LayoutRight{});
  const Result<ArrayView<double, 2>> swapped =
      imce::Reshape(*empty.HostView(), *imce::MakeExtents(3, 0), LayoutRight{});
  ASSERT_TRUE(swapped.ok());
  EXPECT_EQ(swapped->size(), 0);
  // Read-only: the same elements and refusals.
  const ReadOnlyArrayView<double, 3> read = view;
  const Result<ReadOnlyArrayView<double, 2>> read_r =
      imce::Reshape(read, *imce::MakeExtents(2, 12), LayoutRight{});
  ASSERT_TRUE(read_r.ok());
  EXPECT_EQ((*read_r)(1, (4 * 2) + 3), V(1, 2, 3));
  EXPECT_EQ(imce::Reshape(read, *imce::MakeExtents(5, 5), LayoutRight{})
                .status()
                .code(),
            ErrorCode::kShape);
  EXPECT_EQ(imce::Reshape(imce::AsReadOnly(permuted), *imce::MakeExtents(24),
                          LayoutRight{})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(ReadOnlyViewOperations, GiveReadOnlyViewsOfTheSameElements) {
  const Array<double, 3> cube = Cube<LayoutLeft>();
  const ReadOnlyArrayView<double, 3> read = *cube.HostView();
  const Result<ReadOnlyArrayView<double, 2>> slice = imce::Slice(read, 1, 2);
  ASSERT_TRUE(slice.ok());
  EXPECT_EQ((*slice)(1, 3), V(1, 2, 3));
  const Result<ReadOnlyArrayView<double, 3>> p =
      imce::Permute(read, std::array<rank_t, 3>{2, 1, 0});
  ASSERT_TRUE(p.ok());
  EXPECT_EQ((*p)(3, 2, 1), V(1, 2, 3));
  const Result<ReadOnlyArrayView<double, 2>> r =
      imce::Reshape(read, *imce::MakeExtents(6, 4));
  ASSERT_TRUE(r.ok());
  EXPECT_EQ((*r)(1 + (2 * 2), 3), V(1, 2, 3));
  // The refusals are those of the writable operations.
  EXPECT_EQ(imce::Slice(read, 0, 2).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(imce::Permute(read, std::array<rank_t, 3>{1, 1, 0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::Reshape(read, *imce::MakeExtents(6, 4), LayoutRight{})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::Reshape(read, *imce::MakeExtents(5, 5)).status().code(),
            ErrorCode::kShape);
}

}  // namespace
