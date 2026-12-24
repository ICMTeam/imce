// SPDX-License-Identifier: Apache-2.0
// Tests of sequences.h (CTX-F-RANDOM, A2). The Sobol constants are
// computed by reference_values.py from the published Joe-Kuo file with
// the recursion of Joe and Kuo's sobol.cc (ctest
// imce.foundation.random.reference_values checks that they equal the
// values below); the Halton and Hammersley values are worked by hand or
// evaluated digit by digit in long double; the Latin hypercube property is
// checked exactly in long double.
#include "imce/foundation/random/sequences.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/engines.h"

namespace imce::internal_random_test {
namespace {

// Points 0 to 7 of dimensions 1 to 3, times 2^32 (sobol.cc).
constexpr std::array<std::uint32_t, 24> kSobolFirstPoints = {
    0x0U,        0x0U,        0x0U,        0x80000000U, 0x80000000U,
    0x80000000U, 0xc0000000U, 0x40000000U, 0x40000000U, 0x40000000U,
    0xc0000000U, 0xc0000000U, 0x60000000U, 0x60000000U, 0xa0000000U,
    0xe0000000U, 0xe0000000U, 0x20000000U, 0xa0000000U, 0x20000000U,
    0xe0000000U, 0x20000000U, 0xa0000000U, 0x60000000U};
// Digests of the 1024 coordinates times 2^32 of points 0 to 4095 and of
// points 2^32 - 64 to 2^32 - 1 (reference_values.py).
constexpr std::array<std::uint64_t, 1> kSobolDigestLow = {
    0x6de33567a6222325ULL};
constexpr std::array<std::uint64_t, 1> kSobolDigestHigh = {
    0xaa2abc18f41dac25ULL};

std::uint64_t Digest(std::uint64_t h, std::uint32_t x) {
  return (h ^ x) * 0x100000001b3ULL;
}

using Reals = ::testing::Types<float, double>;
template <class T>
class Sequences : public ::testing::Test {};
TYPED_TEST_SUITE(Sequences, Reals);

TEST(SobolSequence, FirstPointsMatchSobolCc) {
  const auto sobol = SobolSequence::Make(3);
  ASSERT_TRUE(sobol.ok());
  std::vector<double> x(3);
  for (std::uint64_t i = 0; i < 8; ++i) {
    ASSERT_TRUE(sobol->Point(i, std::span<double>(x)).ok());
    for (std::size_t j = 0; j < 3; ++j) {
      EXPECT_EQ(x[j], kSobolFirstPoints[(i * 3) + j] * 0x1p-32)
          << "point " << i << " dimension " << j + 1;
    }
  }
}

TEST(SobolSequence, AllDimensionsMatchTheReferenceDigests) {
  const auto sobol = SobolSequence::Make(kSobolMaxDimension);
  ASSERT_TRUE(sobol.ok());
  std::vector<double> x(static_cast<std::size_t>(kSobolMaxDimension));
  const auto digest = [&](std::uint64_t first, std::uint64_t count) {
    std::uint64_t h = 0xcbf29ce484222325ULL;
    for (std::uint64_t i = first; i < first + count; ++i) {
      EXPECT_TRUE(sobol->Point(i, std::span<double>(x)).ok());
      for (const double v : x) {
        h = Digest(h, static_cast<std::uint32_t>(v * 0x1p32));
      }
    }
    return h;
  };
  EXPECT_EQ(digest(0, 4096), kSobolDigestLow[0]);
  EXPECT_EQ(digest((std::uint64_t{1} << 32U) - 64, 64), kSobolDigestHigh[0]);
}

TEST(SobolSequence, EveryDimensionStratifiesThePowersOfTwo) {
  // For m = 1 to 12 the first 2^m points put one coordinate of each
  // dimension in each interval [k/2^m, (k+1)/2^m).
  const auto sobol = SobolSequence::Make(kSobolMaxDimension);
  const auto d = static_cast<std::size_t>(kSobolMaxDimension);
  std::vector<double> points(4096 * d);
  for (std::uint64_t i = 0; i < 4096; ++i) {
    ASSERT_TRUE(
        sobol->Point(i, std::span<double>(points).subspan(i * d, d)).ok());
  }
  for (int m = 1; m <= 12; ++m) {
    const std::size_t n = std::size_t{1} << static_cast<unsigned>(m);
    for (std::size_t j = 0; j < d; ++j) {
      std::vector<bool> seen(n, false);
      for (std::size_t i = 0; i < n; ++i) {
        const auto k =
            static_cast<std::size_t>(std::ldexp(points[(i * d) + j], m));
        ASSERT_LT(k, n);
        ASSERT_FALSE(seen[k]) << "m " << m << " dimension " << j + 1;
        seen[k] = true;
      }
    }
  }
}

TEST(SobolSequence, FloatIsTheDoubleTruncatedTo24Bits) {
  const auto sobol = SobolSequence::Make(50);
  std::vector<double> x(50);
  std::vector<float> y(50);
  for (const std::uint64_t i :
       {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{12345},
        std::uint64_t{0xFFFFFFFFU}}) {
    ASSERT_TRUE(sobol->Point(i, std::span<double>(x)).ok());
    ASSERT_TRUE(sobol->Point(i, std::span<float>(y)).ok());
    for (std::size_t j = 0; j < 50; ++j) {
      EXPECT_EQ(static_cast<double>(y[j]),
                std::ldexp(std::floor(std::ldexp(x[j], 24)), -24));
      EXPECT_LT(y[j], 1.0F);
    }
  }
}

TEST(SobolSequence, RefusesWhatItDoesNotDefine) {
  EXPECT_EQ(SobolSequence::Make(0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(SobolSequence::Make(kSobolMaxDimension + 1).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(kSobolMaxDimension, 1024);
  const auto sobol = SobolSequence::Make(2);
  EXPECT_EQ(sobol->dimensions(), 2);
  std::vector<double> x = {7, 7};
  EXPECT_EQ(sobol->Point(std::uint64_t{1} << 32U, std::span<double>(x)).code(),
            ErrorCode::kIndex);
  std::vector<double> three = {7, 7, 7};
  EXPECT_EQ(sobol->Point(1, std::span<double>(three)).code(),
            ErrorCode::kShape);
  EXPECT_EQ(x, (std::vector<double>{7, 7}));
  EXPECT_EQ(three, (std::vector<double>{7, 7, 7}));
  EXPECT_TRUE(sobol->Point(0xFFFFFFFFU, std::span<double>(x)).ok());
}

// The radical inverse sum_k d_k b^-(k+1) of i in base b, digit by digit in
// long double (64-bit significand: below 2^-60 from the exact value for
// the indices and bases of the tests).
long double RadicalReference(std::uint64_t i, std::uint64_t b) {
  long double value = 0;
  long double scale = 1.0L / static_cast<long double>(b);
  while (i != 0) {
    value += static_cast<long double>(i % b) * scale;
    scale /= static_cast<long double>(b);
    i /= b;
  }
  return value;
}

TEST(HaltonSequence, FirstPointsAreTheRadicalInverses) {
  const auto halton = HaltonSequence::Make(2);
  ASSERT_TRUE(halton.ok());
  const std::vector<double> base2 = {0,     0.5,   0.25,  0.75,  0.125,
                                     0.625, 0.375, 0.875, 0.0625};
  const std::vector<double> base3 = {0,       1.0 / 3, 2.0 / 3,
                                     1.0 / 9, 4.0 / 9, 7.0 / 9,
                                     2.0 / 9, 5.0 / 9, 8.0 / 9};
  std::vector<double> x(2);
  for (std::uint64_t i = 0; i < 9; ++i) {
    ASSERT_TRUE(halton->Point(i, std::span<double>(x)).ok());
    EXPECT_EQ(x[0], base2[i]) << i;
    EXPECT_EQ(x[1], base3[i]) << i;
  }
}

TEST(HaltonSequence, BasesAreTheFirstPrimes) {
  const auto halton = HaltonSequence::Make(kHaltonMaxDimension);
  ASSERT_TRUE(halton.ok());
  const std::span<const std::uint64_t> bases = halton->bases();
  ASSERT_EQ(bases.size(), 1024U);
  const std::vector<std::uint64_t> first = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29};
  for (std::size_t j = 0; j < first.size(); ++j) {
    EXPECT_EQ(bases[j], first[j]);
  }
  // The 1000th prime is 7919 and the 1024th 8161.
  EXPECT_EQ(bases[999], 7919U);
  EXPECT_EQ(bases[1023], 8161U);
}

TYPED_TEST(Sequences, HaltonIsRoundedFromTheRadicalInverse) {
  using T = TypeParam;
  const auto halton = HaltonSequence::Make(kHaltonMaxDimension);
  std::vector<T> x(static_cast<std::size_t>(kHaltonMaxDimension));
  Philox4x32 g(50);
  for (int trial = 0; trial < 40; ++trial) {
    const std::uint64_t i = trial < 2 ? 0xFFFFFFFFU - trial : g();
    ASSERT_TRUE(halton->Point(i, std::span<T>(x)).ok());
    for (std::size_t j = 0; j < x.size(); ++j) {
      const long double exact = RadicalReference(i, halton->bases()[j]);
      ASSERT_LT(x[j], T{1});
      ASSERT_GE(x[j], T{0});
      // double: correctly rounded (half a unit in the last place, plus the
      // reference's error); float: rounded twice, below one unit.
      const long double ulp =
          std::nextafter(x[j], T{2}) - static_cast<long double>(x[j]);
      const long double bound =
          (std::is_same_v<T, double> ? ulp / 2 : ulp) + 0x1p-60L;
      EXPECT_LE(std::fabs(static_cast<long double>(x[j]) - exact), bound)
          << "index " << i << " base " << halton->bases()[j];
    }
  }
}

TEST(HaltonSequence, FloatBelowOneAtTheLastIndex) {
  // phi_2(2^32 - 1) = 1 - 2^-32 rounds to 1 in float.
  const auto halton = HaltonSequence::Make(1);
  std::vector<double> x(1);
  std::vector<float> y(1);
  ASSERT_TRUE(halton->Point(0xFFFFFFFFU, std::span<double>(x)).ok());
  ASSERT_TRUE(halton->Point(0xFFFFFFFFU, std::span<float>(y)).ok());
  EXPECT_EQ(x[0], 1.0 - 0x1p-32);
  EXPECT_EQ(y[0], 1.0F - 0x1p-24F);
}

TEST(HaltonSequence, RefusesWhatItDoesNotDefine) {
  EXPECT_EQ(HaltonSequence::Make(0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(HaltonSequence::Make(kHaltonMaxDimension + 1).status().code(),
            ErrorCode::kInvalidArgument);
  const auto halton = HaltonSequence::Make(2);
  std::vector<double> x = {7, 7};
  EXPECT_EQ(halton->Point(std::uint64_t{1} << 32U, std::span<double>(x)).code(),
            ErrorCode::kIndex);
  std::vector<double> one = {7};
  EXPECT_EQ(halton->Point(1, std::span<double>(one)).code(), ErrorCode::kShape);
  EXPECT_EQ(x, (std::vector<double>{7, 7}));
  EXPECT_EQ(one, (std::vector<double>{7}));
}

TEST(HammersleySet, PointsAreIndexOverCountThenHalton) {
  const auto set = HammersleySet::Make(8, 3);
  ASSERT_TRUE(set.ok());
  EXPECT_EQ(set->points(), 8U);
  const auto halton = HaltonSequence::Make(2);
  std::vector<double> x(3);
  std::vector<double> h(2);
  for (std::uint64_t i = 0; i < 8; ++i) {
    ASSERT_TRUE(set->Point(i, std::span<double>(x)).ok());
    ASSERT_TRUE(halton->Point(i, std::span<double>(h)).ok());
    EXPECT_EQ(x[0], static_cast<double>(i) / 8);
    EXPECT_EQ(x[1], h[0]);
    EXPECT_EQ(x[2], h[1]);
  }
  const auto thirds = HammersleySet::Make(3, 1);
  std::vector<double> t(1);
  ASSERT_TRUE(thirds->Point(1, std::span<double>(t)).ok());
  EXPECT_EQ(t[0], 1.0 / 3);
  // n = 2^32: (2^32 - 1)/2^32 rounds to 1 in float and stays below 1.
  const auto largest = HammersleySet::Make(std::uint64_t{1} << 32U, 1);
  ASSERT_TRUE(largest.ok());
  std::vector<float> f(1);
  ASSERT_TRUE(largest->Point(0xFFFFFFFFU, std::span<float>(f)).ok());
  EXPECT_EQ(f[0], 1.0F - 0x1p-24F);
}

TEST(HammersleySet, RefusesWhatItDoesNotDefine) {
  for (const auto& [n, d] : std::vector<std::pair<std::uint64_t, index_t>>{
           {0, 1},
           {(std::uint64_t{1} << 32U) + 1, 1},
           {4, 0},
           {4, kHaltonMaxDimension + 2}}) {
    EXPECT_EQ(HammersleySet::Make(n, d).status().code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_TRUE(HammersleySet::Make(4, kHaltonMaxDimension + 1).ok());
  const auto set = HammersleySet::Make(4, 2);
  std::vector<double> x = {7, 7};
  EXPECT_EQ(set->Point(4, std::span<double>(x)).code(), ErrorCode::kIndex);
  std::vector<double> one = {7};
  EXPECT_EQ(set->Point(0, std::span<double>(one)).code(), ErrorCode::kShape);
  EXPECT_EQ(x, (std::vector<double>{7, 7}));
  EXPECT_TRUE(set->Point(3, std::span<double>(x)).ok());
}

// Checks that every dimension has exactly one coordinate in each interval
// [k/n, (k+1)/n): x n is exact in long double for these n.
template <class T>
void ExpectLatin(const std::vector<T>& out, index_t n, index_t d) {
  const auto nn = static_cast<std::size_t>(n);
  const auto dd = static_cast<std::size_t>(d);
  for (std::size_t j = 0; j < dd; ++j) {
    std::vector<bool> seen(nn, false);
    for (std::size_t i = 0; i < nn; ++i) {
      const T x = out[(i * dd) + j];
      ASSERT_TRUE(x >= T{0} && x < T{1});
      const long double scaled = static_cast<long double>(x) * n;
      const auto k = static_cast<std::size_t>(std::floor(scaled));
      ASSERT_LT(k, nn);
      ASSERT_FALSE(seen[k]) << "dimension " << j << " interval " << k;
      seen[k] = true;
    }
  }
}

TYPED_TEST(Sequences, LatinHypercubeHasOnePointPerIntervalAndIsReproducible) {
  using T = TypeParam;
  for (const auto& [n, d] : std::vector<std::pair<index_t, index_t>>{
           {1, 1}, {7, 5}, {1000, 3}, {1999, 2}}) {
    std::vector<T> out(static_cast<std::size_t>(n * d));
    Philox4x32 g(60);
    ASSERT_TRUE(LatinHypercube<T>(g, n, d, std::span<T>(out)).ok());
    ExpectLatin(out, n, d);
    std::vector<T> again(out.size());
    Philox4x32 same(60);
    ASSERT_TRUE(LatinHypercube<T>(same, n, d, std::span<T>(again)).ok());
    EXPECT_EQ(out, again);
    if (n > 1) {
      Philox4x32 other(61);
      ASSERT_TRUE(LatinHypercube<T>(other, n, d, std::span<T>(again)).ok());
      EXPECT_NE(out, again);
    }
  }
}

TEST(LatinHypercube, AcceptsTheLargestNumberOfPoints) {
  std::vector<float> out(static_cast<std::size_t>(kLatinHypercubeMaxPoints));
  Philox4x32 g(62);
  ASSERT_TRUE(LatinHypercube<float>(g, kLatinHypercubeMaxPoints, 1,
                                    std::span<float>(out))
                  .ok());
  ExpectLatin(out, kLatinHypercubeMaxPoints, 1);
  EXPECT_EQ(kLatinHypercubeMaxPoints, index_t{1} << 24);
}

TYPED_TEST(Sequences, StratifiedMovesRoundedValuesIntoTheirInterval) {
  using T = TypeParam;
  const T below_one = std::nextafter(T{1}, T{0});
  // (2 + u)/3 with u the largest uniform rounds up to 1 in float.
  for (const index_t n : {3, 7, 1000, 1 << 20}) {
    for (const index_t k : {index_t{0}, n / 2, n - 1}) {
      for (const T u : {T{0}, T{0.5}, below_one}) {
        const T x = internal_random_sequences::Stratified(k, u, n);
        const long double scaled = static_cast<long double>(x) * n;
        EXPECT_GE(scaled, static_cast<long double>(k)) << n << " " << k;
        EXPECT_LT(scaled, static_cast<long double>(k + 1)) << n << " " << k;
      }
    }
  }
  if constexpr (std::is_same_v<T, float>) {
    EXPECT_EQ(internal_random_sequences::Stratified(2, below_one, 3),
              below_one);
  }
}

TEST(LatinHypercube, RefusesWithoutDrawingOrWriting) {
  Philox4x32 g(1);
  std::vector<double> out(6, 7);
  for (const auto& [n, d] : std::vector<std::pair<index_t, index_t>>{
           {0, 1}, {kLatinHypercubeMaxPoints + 1, 1}, {2, 0}, {-1, 3}}) {
    EXPECT_EQ(LatinHypercube<double>(g, n, d, std::span<double>(out)).code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(LatinHypercube<double>(g, 4, 2, std::span<double>(out)).code(),
            ErrorCode::kShape);
  EXPECT_EQ(out, std::vector<double>(6, 7));
  EXPECT_EQ(g.state().used, Philox4x32(1).state().used);
  EXPECT_EQ(g.state().counter.words[0], 0U);
}

}  // namespace
}  // namespace imce::internal_random_test
