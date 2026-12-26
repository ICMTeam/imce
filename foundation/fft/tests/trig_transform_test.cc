// SPDX-License-Identifier: Apache-2.0
// Tests of trig_transform.h (CTX-F-FFT, A1): the discrete cosine and sine
// transforms of types I to IV of rank 1 to 3 for float and double, in every
// space of the build. Expected values are the defining sums of the table of
// trig_transform.h (those of FFTW's REDFT and RODFT kinds) evaluated in
// long double from the rounded inputs, with each angle formed from an
// exact integer residue; the inverse pairs and the exact transform of an
// impulse by kDct1 are checked as well. Errors are relative 2-norm errors
// against 16 u (1 + log2 L) per dimension, L the Stockham length of the
// complex transform of length 2n + 2 (fft_test_support.h, Tolerance()).
#include "imce/foundation/fft/trig_transform.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "fft_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_fft_test {
namespace {

template <class R>
class TrigTransformTest : public ::testing::Test {};
using RealTypes = ::testing::Types<float, double>;
TYPED_TEST_SUITE(TrigTransformTest, RealTypes);

const std::vector<TrigKind>& Kinds() {
  static const std::vector<TrigKind> kinds{
      TrigKind::kDct1, TrigKind::kDct2, TrigKind::kDct3, TrigKind::kDct4,
      TrigKind::kDst1, TrigKind::kDst2, TrigKind::kDst3, TrigKind::kDst4};
  return kinds;
}

std::string Name(TrigKind kind) {
  static const char* const names[] = {"DCT-I", "DCT-II", "DCT-III", "DCT-IV",
                                      "DST-I", "DST-II", "DST-III", "DST-IV"};
  return names[static_cast<int>(kind)];
}

// cos(2 pi r / d) and sin(2 pi r / d) in long double.
long double Cos(std::int64_t r, std::int64_t d) { return Root(r, d).re; }
long double Sin(std::int64_t r, std::int64_t d) { return -Root(r, d).im; }

// The one-dimensional transform of `kind` by the table of
// trig_transform.h.
std::vector<long double> Reference1(TrigKind kind,
                                    const std::vector<long double>& x) {
  const auto n = static_cast<std::int64_t>(x.size());
  std::vector<long double> y(x.size());
  for (std::int64_t k = 0; k < n; ++k) {
    long double s = 0;
    for (std::int64_t j = 0; j < n; ++j) {
      const long double v = x[static_cast<std::size_t>(j)];
      switch (kind) {
        case TrigKind::kDct1:
          if (j == 0) {
            s += v;
          } else if (j == n - 1) {
            s += v * ((k % 2 == 0) ? 1 : -1);
          } else {
            s += 2 * v * Cos(j * k, 2 * (n - 1));
          }
          break;
        case TrigKind::kDct2:
          s += 2 * v * Cos(((2 * j) + 1) * k, 4 * n);
          break;
        case TrigKind::kDct3:
          s += (j == 0) ? v : 2 * v * Cos(j * ((2 * k) + 1), 4 * n);
          break;
        case TrigKind::kDct4:
          s += 2 * v * Cos(((2 * j) + 1) * ((2 * k) + 1), 8 * n);
          break;
        case TrigKind::kDst1:
          s += 2 * v * Sin((j + 1) * (k + 1), 2 * (n + 1));
          break;
        case TrigKind::kDst2:
          s += 2 * v * Sin(((2 * j) + 1) * (k + 1), 4 * n);
          break;
        case TrigKind::kDst3:
          s += (j == n - 1) ? v * ((k % 2 == 0) ? 1 : -1)
                            : 2 * v * Sin((j + 1) * ((2 * k) + 1), 4 * n);
          break;
        case TrigKind::kDst4:
          s += 2 * v * Sin(((2 * j) + 1) * ((2 * k) + 1), 8 * n);
          break;
      }
    }
    y[static_cast<std::size_t>(k)] = s;
  }
  return y;
}

// The separable transform of a shape (first index fastest).
std::vector<Wide> Reference(TrigKind kind, const std::vector<long double>& x,
                            const Shape& s, int dims) {
  std::vector<long double> data = x;
  index_t inner = 1;
  for (int d = 0; d < dims; ++d) {
    const index_t n = s[d];
    const index_t outer = Count(s) / (n * inner);
    for (index_t o = 0; o < outer; ++o) {
      for (index_t q = 0; q < inner; ++q) {
        std::vector<long double> line(static_cast<std::size_t>(n));
        for (index_t j = 0; j < n; ++j) {
          line[static_cast<std::size_t>(j)] =
              data[static_cast<std::size_t>((o * n * inner) + q + (inner * j))];
        }
        const std::vector<long double> t = Reference1(kind, line);
        for (index_t k = 0; k < n; ++k) {
          data[static_cast<std::size_t>((o * n * inner) + q + (inner * k))] =
              t[static_cast<std::size_t>(k)];
        }
      }
    }
    inner *= n;
  }
  std::vector<Wide> w(data.size());
  for (std::size_t i = 0; i < data.size(); ++i) {
    w[i] = {data[i], 0};
  }
  return w;
}

template <class R>
std::vector<R> RealData(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<R> x(static_cast<std::size_t>(Count(s)));
  for (R& value : x) {
    value = static_cast<R>(v.Next());
  }
  return x;
}

template <class R, rank_t Rank>
std::vector<R> Run(MemorySpace space, TrigKind kind, const Shape& s,
                   const std::vector<R>& x) {
  const Extents<Rank> e = ExtentsOf<Rank>(s);
  Array<R, Rank> in = MakeArray<R, Rank>(space, e, x);
  Result<Array<R, Rank>> out = CreateArray<R>(space, e);
  EXPECT_TRUE(out.ok());
  const Status status = TrigTransform<R, Rank>(kind, in.view(), out->view());
  EXPECT_TRUE(status.ok()) << status.message();
  return Read(*out);
}

template <class R, rank_t Rank>
void Check(TrigKind kind, const Shape& s, std::uint64_t seed) {
  const std::vector<R> x = RealData<R>(s, seed);
  std::vector<long double> wide(x.begin(), x.end());
  const std::vector<Wide> exact = Reference(kind, wide, s, Rank);
  for (const MemorySpace space : Spaces()) {
    const std::vector<R> got = Run<R, Rank>(space, kind, s, x);
    EXPECT_LE(RelativeError(WidenReal(got), exact), Tolerance<R>(s, Rank, 2))
        << Name(kind) << " " << SpaceName(space) << " " << s[0] << "x" << s[1]
        << "x" << s[2];
  }
}

TYPED_TEST(TrigTransformTest, OneDimensionMatchesTheDefiningSums) {
  using R = TypeParam;
  for (const TrigKind kind : Kinds()) {
    for (index_t n = (kind == TrigKind::kDct1 ? 2 : 1); n <= 40; ++n) {
      Check<R, 1>(kind, {n, 1, 1}, 3 + static_cast<std::uint64_t>(n));
    }
    for (const index_t n : {64, 97, 100, 255, 257}) {
      Check<R, 1>(kind, {n, 1, 1}, 5 + static_cast<std::uint64_t>(n));
    }
  }
}

TYPED_TEST(TrigTransformTest, TwoAndThreeDimensionsMatchTheDefiningSums) {
  using R = TypeParam;
  for (const TrigKind kind : Kinds()) {
    Check<R, 2>(kind, {6, 5, 1}, 11);
    Check<R, 2>(kind, {2, 37, 1}, 13);
    Check<R, 3>(kind, {4, 3, 7}, 17);
    Check<R, 3>(kind, {5, 2, 2}, 19);
  }
}

TYPED_TEST(TrigTransformTest, ADct1OfAnImpulseIsOneExactly) {
  using R = TypeParam;
  // Y_k = x_0 = 1 for x = (1, 0, ..., 0): the complex transform of an
  // impulse is exactly 1 (fft_test.cc), and its real part is taken.
  for (const index_t n : {2, 3, 10, 33, 64}) {
    std::vector<R> x(static_cast<std::size_t>(n));
    x[0] = R{1};
    for (const MemorySpace space : Spaces()) {
      for (const R y : Run<R, 1>(space, TrigKind::kDct1, {n, 1, 1}, x)) {
        ASSERT_EQ(y, R{1}) << SpaceName(space) << " n " << n;
      }
    }
  }
}

TYPED_TEST(TrigTransformTest, InversePairsReturnTheInputTimesTheFactor) {
  using R = TypeParam;
  struct Pair {
    TrigKind first;
    TrigKind second;
    std::function<index_t(index_t)> factor;
  };
  const std::vector<Pair> pairs{
      {TrigKind::kDct2, TrigKind::kDct3, [](index_t n) { return 2 * n; }},
      {TrigKind::kDct3, TrigKind::kDct2, [](index_t n) { return 2 * n; }},
      {TrigKind::kDst2, TrigKind::kDst3, [](index_t n) { return 2 * n; }},
      {TrigKind::kDst3, TrigKind::kDst2, [](index_t n) { return 2 * n; }},
      {TrigKind::kDct4, TrigKind::kDct4, [](index_t n) { return 2 * n; }},
      {TrigKind::kDst4, TrigKind::kDst4, [](index_t n) { return 2 * n; }},
      {TrigKind::kDct1, TrigKind::kDct1, [](index_t n) { return 2 * (n - 1); }},
      {TrigKind::kDst1, TrigKind::kDst1,
       [](index_t n) { return 2 * (n + 1); }}};
  const Shape s{9, 4, 1};
  const std::vector<R> x = RealData<R>(s, 29);
  for (const Pair& p : pairs) {
    for (const MemorySpace space : Spaces()) {
      const std::vector<R> once = Run<R, 2>(space, p.first, s, x);
      const std::vector<R> twice = Run<R, 2>(space, p.second, s, once);
      const auto scale =
          static_cast<long double>(p.factor(s[0]) * p.factor(s[1]));
      std::vector<Wide> scaled = WidenReal(twice);
      for (Wide& w : scaled) {
        w.re /= scale;
      }
      EXPECT_LE(RelativeError(scaled, WidenReal(x)), 4 * Tolerance<R>(s, 2, 2))
          << Name(p.first) << " then " << Name(p.second) << " "
          << SpaceName(space);
    }
  }
}

TYPED_TEST(TrigTransformTest, SharedMemoryGivesTheSameResult) {
  using R = TypeParam;
  const Shape s{7, 6, 1};
  const std::vector<R> x = RealData<R>(s, 37);
  for (const MemorySpace space : Spaces()) {
    const std::vector<R> separate = Run<R, 2>(space, TrigKind::kDst2, s, x);
    // The baseline itself against the defining sums.
    EXPECT_LE(
        RelativeError(
            WidenReal(separate),
            Reference(TrigKind::kDst2,
                      std::vector<long double>(x.begin(), x.end()), s, 2)),
        Tolerance<R>(s, 2, 2))
        << SpaceName(space);
    Array<R, 2> a = MakeArray<R, 2>(space, ExtentsOf<2>(s), x);
    ASSERT_TRUE(
        (TrigTransform<R, 2>(TrigKind::kDst2, a.view(), a.view()).ok()));
    EXPECT_EQ(Read(a), separate) << SpaceName(space);
  }
}

TYPED_TEST(TrigTransformTest, EmptyArraysAreAccepted) {
  using R = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Result<Array<R, 2>> a = CreateArray<R>(space, *MakeExtents(0, 5));
    ASSERT_TRUE(a.ok());
    for (const TrigKind kind : Kinds()) {
      EXPECT_TRUE((TrigTransform<R, 2>(kind, a->view(), a->view()).ok()))
          << Name(kind) << " " << SpaceName(space);
    }
    Result<Array<R, 3>> b = CreateArray<R>(space, *MakeExtents(3, 0, 2));
    ASSERT_TRUE(b.ok());
    EXPECT_TRUE(
        (TrigTransform<R, 3>(TrigKind::kDst1, b->view(), b->view()).ok()))
        << SpaceName(space);
  }
}

// ------------------------------------------------------------- refusals

template <class R, rank_t Rank>
ArrayView<R, Rank> Labelled(R* data, index_t count, MemorySpace space,
                            const Extents<Rank>& e) {
  Result<ArrayView<R, Rank>> v =
      MakeArrayView(View<R>(data, count, space), *MakeLayout(e, LayoutLeft{}));
  EXPECT_TRUE(v.ok());
  return *v;
}

TYPED_TEST(TrigTransformTest, RefusesAKindOutsideItsEnumerators) {
  using R = TypeParam;
  std::vector<R> in(4, R{1});
  std::vector<R> out(4, R{7});
  const Extents<1> e = *MakeExtents(4);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ((TrigTransform<R, 1>(static_cast<TrigKind>(8),
                                 Labelled(in.data(), 4, MemorySpace::kHost, e),
                                 Labelled(out.data(), 4, MemorySpace::kHost, e))
                 .code()),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(out, std::vector<R>(4, R{7}));
}

TYPED_TEST(TrigTransformTest, RefusesExtentsThatDoNotAgree) {
  using R = TypeParam;
  std::vector<R> in(6, R{1});
  std::vector<R> out(6, R{7});
  EXPECT_EQ(
      (TrigTransform<R, 2>(
           TrigKind::kDct2,
           Labelled(in.data(), 6, MemorySpace::kHost, *MakeExtents(2, 3)),
           Labelled(out.data(), 6, MemorySpace::kHost, *MakeExtents(3, 2)))
           .code()),
      ErrorCode::kShape);
  EXPECT_EQ(out, std::vector<R>(6, R{7}));
}

TYPED_TEST(TrigTransformTest, RefusesADct1ExtentOfOne) {
  using R = TypeParam;
  std::vector<R> in(3, R{1});
  std::vector<R> out(3, R{7});
  const Extents<2> e = *MakeExtents(3, 1);
  EXPECT_EQ((TrigTransform<R, 2>(TrigKind::kDct1,
                                 Labelled(in.data(), 3, MemorySpace::kHost, e),
                                 Labelled(out.data(), 3, MemorySpace::kHost, e))
                 .code()),
            ErrorCode::kShape);
  EXPECT_EQ(out, std::vector<R>(3, R{7}));
  // The other kinds accept an extent of 1.
  EXPECT_TRUE(
      (TrigTransform<R, 2>(TrigKind::kDct2,
                           Labelled(in.data(), 3, MemorySpace::kHost, e),
                           Labelled(out.data(), 3, MemorySpace::kHost, e))
           .ok()));
}

TYPED_TEST(TrigTransformTest, RefusesOperandsInDifferentSpaces) {
  using R = TypeParam;
  std::vector<R> in(4, R{1});
  std::vector<R> out(4, R{7});
  const Extents<1> e = *MakeExtents(4);
  EXPECT_EQ((TrigTransform<R, 1>(
                 TrigKind::kDst4, Labelled(in.data(), 4, MemorySpace::kHost, e),
                 Labelled(out.data(), 4, MemorySpace::kDevice, e))
                 .code()),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(out, std::vector<R>(4, R{7}));
}

TYPED_TEST(TrigTransformTest, RefusesExtentsTooLargeToIndex) {
  using R = TypeParam;
  std::vector<R> in(1);
  std::vector<R> out(1, R{7});
  const Extents<2> e = *MakeExtents(0, index_t{1} << 41);
  EXPECT_EQ((TrigTransform<R, 2>(TrigKind::kDct3,
                                 Labelled(in.data(), 0, MemorySpace::kHost, e),
                                 Labelled(out.data(), 0, MemorySpace::kHost, e))
                 .code()),
            ErrorCode::kOverflow);
  EXPECT_EQ(out[0], R{7});
}

TYPED_TEST(TrigTransformTest, RefusesMoreThan2To59Elements) {
  using R = TypeParam;
  // 2^30 x 2^30 elements: the views claim memory they do not have, and the
  // routine refuses before any access.
  std::vector<R> in(1, R{1});
  std::vector<R> out(1, R{7});
  const index_t n = index_t{1} << 30;
  const Extents<2> e = *MakeExtents(n, n);
  EXPECT_EQ(
      (TrigTransform<R, 2>(TrigKind::kDct2,
                           Labelled(in.data(), n * n, MemorySpace::kHost, e),
                           Labelled(out.data(), n * n, MemorySpace::kHost, e))
           .code()),
      ErrorCode::kOverflow);
  EXPECT_EQ(out[0], R{7});
}

TYPED_TEST(TrigTransformTest, RefusesTheDeviceWhereItIsUnavailable) {
  using R = TypeParam;
  if (kDeviceBuild) {
    // The CUDA build requires the device, so nothing is refused there.
    EXPECT_TRUE(DeviceAvailable());
    return;
  }
  std::vector<R> in(4, R{1});
  std::vector<R> out(4, R{7});
  const Extents<1> e = *MakeExtents(4);
  EXPECT_EQ(
      (TrigTransform<R, 1>(TrigKind::kDct2,
                           Labelled(in.data(), 4, MemorySpace::kDevice, e),
                           Labelled(out.data(), 4, MemorySpace::kDevice, e))
           .code()),
      ErrorCode::kUnavailable);
  EXPECT_EQ(out, std::vector<R>(4, R{7}));
}

}  // namespace
}  // namespace imce::internal_fft_test
