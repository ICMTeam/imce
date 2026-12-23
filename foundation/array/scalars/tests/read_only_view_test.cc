// SPDX-License-Identifier: Apache-2.0
// Tests of ReadOnlyArrayView (CTX-F-SCALARS A1, read-only views distinct
// from writable ones): what it cannot do is checked at compile time
// (static assertions on its types and on which calls are well-formed), and
// what it reads at run time against values written by hand through a
// writable view.
#include "imce/foundation/array/scalars/read_only_view.h"

#include <gtest/gtest.h>

#include <array>
#include <span>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/sums.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::Array;
using imce::ArrayView;
using imce::Complex;
using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::ReadOnlyArrayView;

using Writable = ArrayView<double, 2>;
using ReadOnly = ReadOnlyArrayView<double, 2>;

// Element access gives const references and pointers to const.
static_assert(std::is_same_v<decltype(std::declval<const ReadOnly&>()(0, 0)),
                             const double&>);
static_assert(
    std::is_same_v<decltype(std::declval<const ReadOnly&>().AtLinear(0)),
                   const double&>);
static_assert(std::is_same_v<decltype(std::declval<const ReadOnly&>().data()),
                             const double*>);
static_assert(std::is_same_v<decltype(std::declval<const ReadOnly&>().At(
                                 std::declval<std::span<const index_t, 2>>())),
                             imce::Result<const double*>>);
static_assert(!std::is_assignable_v<
              decltype(std::declval<const ReadOnly&>()(0, 0)), double>);

// A writable view converts to a read-only one, never back.
static_assert(std::is_convertible_v<Writable, ReadOnly>);
static_assert(!std::is_convertible_v<ReadOnly, Writable>);
static_assert(!std::is_constructible_v<Writable, ReadOnly>);
static_assert(!std::is_same_v<Writable, ReadOnly>);
// Like ArrayView, it is trivially copyable (passed to device work by value).
static_assert(std::is_trivially_copyable_v<ReadOnly>);

// The operations that write do not accept a read-only view as their
// output; those that only read accept it.
template <class View>
concept Fillable = requires(const View& view) { imce::Fill(view, 1.0); };
struct Identity {
  double operator()(double x) const noexcept { return x; }
};
template <class View>
concept Transformable = requires(const View& out, const Writable& in) {
  imce::Transform(out, Identity{}, in);
};
template <class View>
concept AssignableTo =
    requires(const View& out, const Writable& in) { imce::Assign(out, in); };
template <class View>
concept Summable = requires(const View& view) { imce::Sum(view); };
static_assert(Fillable<Writable> && !Fillable<ReadOnly>);
static_assert(Transformable<Writable> && !Transformable<ReadOnly>);
static_assert(AssignableTo<Writable> && !AssignableTo<ReadOnly>);
static_assert(Summable<Writable> && Summable<ReadOnly>);
static_assert(Summable<ReadOnlyArrayView<Complex<float>, 1>>);

Array<double, 2> Numbered() {
  imce::Result<Array<double, 2>> array =
      imce::CreateArray<double>(MemorySpace::kHost, *imce::MakeExtents(3, 4));
  EXPECT_TRUE(array.ok());
  const Writable view = *array->HostView();
  for (index_t i = 0; i < 3; ++i) {
    for (index_t j = 0; j < 4; ++j) {
      view(i, j) = static_cast<double>((10 * i) + j);
    }
  }
  return std::move(array).value();
}

TEST(ReadOnlyArrayView, ReadsTheElementsOfItsWritableView) {
  const Array<double, 2> array = Numbered();
  const Writable writable = *array.HostView();
  const ReadOnly read = imce::AsReadOnly(writable);
  EXPECT_EQ(read.data(), writable.data());
  EXPECT_EQ(read.extents(), writable.extents());
  EXPECT_EQ(read.extent(0), 3);
  EXPECT_EQ(read.extent(1), 4);
  EXPECT_EQ(read.size(), 12);
  EXPECT_EQ(read.space(), MemorySpace::kHost);
  EXPECT_TRUE(read.layout().SameMapping(writable.layout()));
  for (index_t i = 0; i < 3; ++i) {
    for (index_t j = 0; j < 4; ++j) {
      EXPECT_EQ(read(i, j), static_cast<double>((10 * i) + j));
      const std::array<index_t, 2> at = {i, j};
      EXPECT_EQ(*read.At(at), &writable(i, j));
    }
  }
  // Numbered with the first index fastest: k = i + 3j.
  EXPECT_EQ(read.AtLinear(4), 11.0);
  // Implicit conversion; a change through the writable view is seen.
  const ReadOnly converted = writable;
  writable(2, 3) = -1.0;
  EXPECT_EQ(converted(2, 3), -1.0);
  // A default view has no elements.
  EXPECT_EQ(ReadOnly().size(), 0);
}

TEST(ReadOnlyArrayView, CheckedAccessRefusesWhatArrayViewRefuses) {
  const Array<double, 2> array = Numbered();
  const ReadOnly read = *array.HostView();
  const std::array<index_t, 2> outside = {3, 0};
  EXPECT_EQ(read.At(outside).status().code(), ErrorCode::kIndex);
  const std::array<index_t, 2> negative = {0, -1};
  EXPECT_EQ(read.At(negative).status().code(), ErrorCode::kIndex);
  // Host memory labelled as device memory is refused for host access.
  std::array<double, 4> memory{};
  const imce::Result<ArrayView<double, 1>> device = imce::MakeArrayView(
      imce::View<double>(memory.data(), 4, MemorySpace::kDevice),
      *imce::MakeLayout(*imce::MakeExtents(4)));
  ASSERT_TRUE(device.ok());
  const ReadOnlyArrayView<double, 1> read_device = *device;
  const std::array<index_t, 1> first = {0};
  EXPECT_EQ(read_device.At(first).status().code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(read_device.space(), MemorySpace::kDevice);
}

TEST(ReadOnlyArrayView, SubviewIsReadOnlyAndRefusesAsArrayView) {
  const Array<double, 2> array = Numbered();
  const ReadOnly read = *array.HostView();
  const std::array<index_t, 2> offsets = {1, 2};
  const imce::Result<ReadOnly> part =
      imce::Subview(read, offsets, *imce::MakeExtents(2, 2));
  ASSERT_TRUE(part.ok());
  EXPECT_EQ((*part)(0, 0), 12.0);
  EXPECT_EQ((*part)(1, 1), 23.0);
  const std::array<index_t, 2> beyond = {2, 2};
  EXPECT_EQ(
      imce::Subview(read, beyond, *imce::MakeExtents(2, 2)).status().code(),
      ErrorCode::kIndex);
}

TEST(ReadOnlyArrayView, SumsAsTheWritableView) {
  const Array<double, 2> array = Numbered();
  const ReadOnly read = *array.HostView();
  // Sum over i < 3, j < 4 of 10i + j = 10 * 4 * 3 + 3 * 6 = 138.
  EXPECT_EQ(*imce::Sum(read), 138.0);
  imce::Result<Array<Complex<double>, 1>> z =
      imce::CreateArray<Complex<double>>(MemorySpace::kHost,
                                         *imce::MakeExtents(2));
  ASSERT_TRUE(z.ok());
  (*z->HostView())(0) = Complex<double>(1.0, 2.0);
  (*z->HostView())(1) = Complex<double>(0.5, -3.0);
  const ReadOnlyArrayView<Complex<double>, 1> read_z = *z->HostView();
  EXPECT_EQ(*imce::Sum(read_z), Complex<double>(1.5, -1.0));
}

}  // namespace
