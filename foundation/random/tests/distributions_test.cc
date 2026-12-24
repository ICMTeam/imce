// SPDX-License-Identifier: Apache-2.0
// Tests of distributions.h (CTX-F-RANDOM, A1). Exact cases use scripted
// engines, whose words fix the uniforms; the expected values are worked by
// hand from the documented formulas. Statistical cases draw from Philox4x32
// with fixed seeds and compare with the exact distribution: the
// Kolmogorov-Smirnov statistic against the CDF (evaluated in long double
// from closed forms) below the Dvoretzky-Kiefer-Wolfowitz threshold, the
// chi-square statistic against the exact probabilities below its quantile,
// or a sample moment within six standard errors, each at significance
// about 1e-6 (random_test_support.h).
#include "imce/foundation/random/distributions.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/engines.h"
#include "random_test_support.h"

namespace imce::internal_random_test {
namespace {

using Reals = ::testing::Types<float, double>;

template <class T>
class RealDistributions : public ::testing::Test {};
TYPED_TEST_SUITE(RealDistributions, Reals);

constexpr std::size_t kSamples = 100000;

template <class T, class D>
std::vector<T> Draw(const D& distribution, std::uint64_t seed,
                    std::size_t n = kSamples) {
  Philox4x32 g(seed);
  std::vector<T> out(n);
  for (T& x : out) {
    x = distribution.Sample(g);
  }
  return out;
}

template <class T>
void ExpectKs(const std::vector<T>& samples,
              const std::function<long double(long double)>& cdf) {
  const long double d = KsStatistic(samples, cdf);
  EXPECT_LT(d, KsThreshold(samples.size()));
  std::cout << "KS statistic " << static_cast<double>(d) << " (threshold "
            << KsThreshold(samples.size()) << ")\n";
}

long double NormalCdf(long double x) {
  return std::erfc(-x / std::numbers::sqrt2_v<long double>) / 2;
}

TEST(UniformUnit, IsTheTopBitsTimesAPowerOfTwo) {
  Scripted<std::uint32_t> ones32({0xFFFFFFFFU});
  EXPECT_EQ(UniformUnit<float>(ones32), 1.0F - 0x1p-24F);
  EXPECT_EQ(UniformUnit<double>(ones32), 1.0 - 0x1p-53);
  EXPECT_EQ(ones32.calls(), 3U);
  Scripted<std::uint64_t> ones64({~std::uint64_t{0}});
  EXPECT_EQ(UniformUnit<float>(ones64), 1.0F - 0x1p-24F);
  EXPECT_EQ(UniformUnit<double>(ones64), 1.0 - 0x1p-53);
  EXPECT_EQ(ones64.calls(), 2U);
  Scripted<std::uint32_t> words({0x00000100U, 0x00000000U, 0x00000800U});
  EXPECT_EQ(UniformUnit<float>(words), 0x1p-24F);
  // The 64-bit word 0x00000000'00000800: the high half first.
  EXPECT_EQ(UniformUnit<double>(words), 0x1p-53);
  Scripted<std::uint64_t> zero({0});
  EXPECT_EQ(UniformUnit<float>(zero), 0.0F);
  EXPECT_EQ(UniformUnit<double>(zero), 0.0);
  Scripted<std::uint64_t> high({std::uint64_t{0x80000000U} << 32U});
  EXPECT_EQ(UniformUnit<float>(high), 0.5F);
  EXPECT_EQ(UniformUnit<double>(high), 0.5);
}

TYPED_TEST(RealDistributions, UniformLiesInItsIntervalAndFitsItsCdf) {
  using T = TypeParam;
  const auto u = UniformDistribution<T>::Make(T{-2}, T{3});
  ASSERT_TRUE(u.ok());
  const std::vector<T> x = Draw<T>(*u, 1);
  for (const T v : x) {
    ASSERT_TRUE(v >= T{-2} && v < T{3});
  }
  ExpectKs(x, [](long double v) { return (v + 2) / 5; });
  // 1 + (2 - 1)(1 - 2^-p) rounds to 2 (a tie to even); it becomes the
  // largest value below 2.
  const auto one_two = UniformDistribution<T>::Make(T{1}, T{2});
  Scripted<std::uint64_t> ones({~std::uint64_t{0}});
  EXPECT_EQ(one_two->Sample(ones), std::nextafter(T{2}, T{1}));
}

TYPED_TEST(RealDistributions, UniformRefusesInvalidIntervals) {
  using T = TypeParam;
  const T inf = std::numeric_limits<T>::infinity();
  const T nan = std::numeric_limits<T>::quiet_NaN();
  const T big = std::numeric_limits<T>::max();
  for (const auto& [a, b] : std::vector<std::pair<T, T>>{{1, 1},
                                                         {2, 1},
                                                         {nan, 1},
                                                         {0, nan},
                                                         {-inf, 0},
                                                         {0, inf},
                                                         {-big, big}}) {
    EXPECT_EQ(UniformDistribution<T>::Make(a, b).status().code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_TRUE(UniformDistribution<T>::Make(-big / 2, big / 2).ok());
}

TEST(UniformIntDistribution, FitsTheUniformProbabilities) {
  const auto d = UniformIntDistribution::Make(-3, 7);
  ASSERT_TRUE(d.ok());
  Philox4x32 g(2);
  std::vector<double> counts(11, 0);
  const std::size_t n = 110000;
  for (std::size_t i = 0; i < n; ++i) {
    const std::int64_t k = d->Sample(g);
    ASSERT_TRUE(k >= -3 && k <= 7);
    counts[static_cast<std::size_t>(k + 3)] += 1;
  }
  const auto [statistic, freedom] =
      ChiSquare(counts, std::vector<long double>(11, 1.0L / 11), n);
  EXPECT_EQ(freedom, 10U);
  EXPECT_LT(statistic, ChiSquareThreshold(freedom));
}

TEST(UniformIntDistribution, RejectsWordsAboveTheRangeAndCoversTheExtremes) {
  // [0, 2]: the mask is 3; the words 3 and 7 give 3 > 2 and are rejected.
  const auto small = UniformIntDistribution::Make(0, 2);
  Scripted<std::uint64_t> words({3, 7, 2});
  EXPECT_EQ(small->Sample(words), 2);
  EXPECT_EQ(words.calls(), 3U);
  // A 32-bit engine: each attempt takes two words, the first the high half.
  Scripted<std::uint32_t> halves({0xFFFFFFFFU, 0x00000001U});
  const auto wide = UniformIntDistribution::Make(0, 0xFFFFFFFFFLL);
  EXPECT_EQ(wide->Sample(halves), 0xF00000001LL);
  const std::int64_t lowest = std::numeric_limits<std::int64_t>::min();
  const std::int64_t highest = std::numeric_limits<std::int64_t>::max();
  const auto all = UniformIntDistribution::Make(lowest, highest);
  Scripted<std::uint64_t> zero({0});
  Scripted<std::uint64_t> ones({~std::uint64_t{0}});
  EXPECT_EQ(all->Sample(zero), lowest);
  EXPECT_EQ(all->Sample(ones), highest);
  const auto single = UniformIntDistribution::Make(5, 5);
  EXPECT_EQ(single->Sample(ones), 5);
  EXPECT_EQ(UniformIntDistribution::Make(1, 0).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RealDistributions, NormalIsBoxMullerAndFitsItsCdf) {
  using T = TypeParam;
  const auto n = NormalDistribution<T>::Make(T{2}, T{3});
  ASSERT_TRUE(n.ok());
  ExpectKs(Draw<T>(*n, 3),
           [](long double x) { return NormalCdf((x - 2) / 3); });
  // u1 = 1 - 1/2 and u2 = 1/4 (cosine 0, up to rounding of pi/2), then
  // u1 = 1 - 0 and any u2 (radius 0).
  const std::uint64_t half = std::uint64_t{1} << 63U;
  Scripted<std::uint64_t> words({half, half >> 1U, 0, half});
  const auto standard = NormalDistribution<T>::Make(T{0}, T{1});
  const long double radius = std::sqrt(2 * std::numbers::ln2_v<long double>);
  const T first = standard->Sample(words);
  EXPECT_NEAR(static_cast<double>(first), 0.0,
              static_cast<double>(radius) * 4 *
                  static_cast<double>(std::numeric_limits<T>::epsilon()));
  EXPECT_EQ(standard->Sample(words), T{0});
  EXPECT_EQ(words.calls(), 4U);
}

TYPED_TEST(RealDistributions, NormalRefusesInvalidParameters) {
  using T = TypeParam;
  const T inf = std::numeric_limits<T>::infinity();
  const T nan = std::numeric_limits<T>::quiet_NaN();
  for (const auto& [mean, sd] : std::vector<std::pair<T, T>>{
           {0, 0}, {0, -1}, {0, inf}, {0, nan}, {inf, 1}, {nan, 1}}) {
    EXPECT_EQ(NormalDistribution<T>::Make(mean, sd).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(RealDistributions, ExponentialFitsItsCdf) {
  using T = TypeParam;
  const auto e = ExponentialDistribution<T>::Make(T{0.5});
  ASSERT_TRUE(e.ok());
  const std::vector<T> x = Draw<T>(*e, 4);
  for (const T v : x) {
    ASSERT_GE(v, T{0});
  }
  ExpectKs(x, [](long double v) { return 1 - std::exp(-v / 2); });
  // U = 0 gives 0; the largest U gives p ln 2 / rate.
  Scripted<std::uint64_t> words({0, ~std::uint64_t{0}});
  EXPECT_EQ(e->Sample(words), T{0});
  const int p = std::numeric_limits<T>::digits;
  EXPECT_NEAR(static_cast<double>(e->Sample(words)), 2 * p * std::log(2.0),
              1e-4);
  for (const T rate : {T{0}, T{-1}, std::numeric_limits<T>::infinity(),
                       std::numeric_limits<T>::quiet_NaN()}) {
    EXPECT_EQ(ExponentialDistribution<T>::Make(rate).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

// The regularised lower incomplete gamma function P(k, x) for the shapes
// of the test, in closed form: P(1/2, x) = erf(sqrt x), P(k + 1, x) =
// P(k, x) - x^k e^-x / Gamma(k + 1), and P(n, x) = 1 - e^-x sum_{j<n} x^j/j!
// for integer n.
long double GammaCdf(long double k, long double x) {
  if (x <= 0) {
    return 0;
  }
  if (k == std::floor(k)) {
    long double term = 1;
    long double sum = 1;
    for (int j = 1; j < static_cast<int>(k); ++j) {
      term *= x / j;
      sum += term;
    }
    return 1 - (std::exp(-x) * sum);
  }
  long double p = std::erf(std::sqrt(x));
  for (int j = 0; 0.5L + j < k; ++j) {
    const long double a = 0.5L + j;
    p -= std::exp((a * std::log(x)) - x - std::lgamma(a + 1));
  }
  return p;
}

TYPED_TEST(RealDistributions, GammaFitsItsCdf) {
  using T = TypeParam;
  std::uint64_t seed = 10;
  for (const T shape : {T{0.5}, T{1}, T{2.5}, T{3}, T{20}}) {
    const auto g = GammaDistribution<T>::Make(shape, T{2});
    ASSERT_TRUE(g.ok());
    const std::vector<T> x = Draw<T>(*g, seed++, 50000);
    for (const T v : x) {
      ASSERT_GE(v, T{0});
    }
    const auto k = static_cast<long double>(shape);
    ExpectKs(x, [k](long double v) { return GammaCdf(k, v / 2); });
  }
  const T inf = std::numeric_limits<T>::infinity();
  const T nan = std::numeric_limits<T>::quiet_NaN();
  for (const auto& [shape, scale] : std::vector<std::pair<T, T>>{
           {0, 1}, {-1, 1}, {inf, 1}, {nan, 1}, {1, 0}, {1, inf}, {1, nan}}) {
    EXPECT_EQ(GammaDistribution<T>::Make(shape, scale).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

TEST(PoissonDistribution, FitsTheProbabilitiesInBothRegimes) {
  std::uint64_t seed = 20;
  for (const double mean : {0.5, 4.0, 9.5, 10.0, 30.0, 250.0}) {
    const auto d = PoissonDistribution::Make(mean);
    ASSERT_TRUE(d.ok());
    Philox4x32 g(seed++);
    const auto top =
        static_cast<std::size_t>(mean + (12 * std::sqrt(mean)) + 20);
    std::vector<double> counts(top + 1, 0);
    for (std::size_t i = 0; i < kSamples; ++i) {
      const std::int64_t k = d->Sample(g);
      ASSERT_GE(k, 0);
      counts[std::min(static_cast<std::size_t>(k), top)] += 1;
    }
    // Exact probabilities; the last bin holds the tail k >= top.
    std::vector<long double> p(top + 1);
    long double below = 0;
    const long double mu = mean;
    for (std::size_t k = 0; k < top; ++k) {
      const auto kk = static_cast<long double>(k);
      p[k] = std::exp((kk * std::log(mu)) - mu - std::lgamma(kk + 1));
      below += p[k];
    }
    p[top] = 1 - below;
    const auto [statistic, freedom] = ChiSquare(counts, p, kSamples);
    EXPECT_LT(statistic, ChiSquareThreshold(freedom)) << "mean " << mean;
    std::cout << "Poisson mean " << mean << ": chi-square " << statistic
              << " with " << freedom << " degrees of freedom (threshold "
              << ChiSquareThreshold(freedom) << ")\n";
  }
}

TEST(PoissonDistribution, RefusesMeansOutsideItsDomain) {
  for (const double mean : {0.0, -1.0, std::nextafter(kPoissonMaxMean, 2e9),
                            std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::quiet_NaN()}) {
    EXPECT_EQ(PoissonDistribution::Make(mean).status().code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_TRUE(PoissonDistribution::Make(kPoissonMaxMean).ok());
  EXPECT_TRUE(PoissonDistribution::Make(1e-300).ok());
  EXPECT_EQ(kPoissonMaxMean, 1e9);
}

// The covariance of the tests and its Cholesky factor, computed here in
// long double by the textbook recurrence.
constexpr std::size_t kDim = 3;
constexpr std::array<double, 9> kCovariance = {4,   2,   0.6, 2, 5,
                                               1.5, 0.6, 1.5, 3};
constexpr std::array<double, 3> kMean = {1, -2, 0.5};

std::vector<long double> ReferenceFactor() {
  std::vector<long double> l(kDim * kDim, 0);
  for (std::size_t i = 0; i < kDim; ++i) {
    for (std::size_t j = 0; j <= i; ++j) {
      long double s = kCovariance[(i * kDim) + j];
      for (std::size_t k = 0; k < j; ++k) {
        s -= l[(i * kDim) + k] * l[(j * kDim) + k];
      }
      l[(i * kDim) + j] = i == j ? std::sqrt(s) : s / l[(j * kDim) + j];
    }
  }
  return l;
}

template <class T, std::size_t N>
std::vector<T> As(const std::array<double, N>& v) {
  return std::vector<T>(v.begin(), v.end());
}

TYPED_TEST(RealDistributions, MultivariateNormalIsMeanPlusFactorTimesNormals) {
  using T = TypeParam;
  const std::vector<T> mean = As<T>(kMean);
  const std::vector<T> cov = As<T>(kCovariance);
  const auto d = MultivariateNormalDistribution<T>::Make(mean, cov);
  ASSERT_TRUE(d.ok()) << d.status().message();
  EXPECT_EQ(d->dimension(), kDim);
  const std::vector<long double> l = ReferenceFactor();
  const auto eps = static_cast<long double>(std::numeric_limits<T>::epsilon());
  for (std::size_t i = 0; i < kDim * kDim; ++i) {
    EXPECT_LE(std::fabs(static_cast<long double>(d->factor()[i]) - l[i]),
              eps * std::fabs(l[i]));
  }
  // Each sample is mean + L z with z three standard normals drawn in order.
  Philox4x32 g(30);
  Philox4x32 copy = g;
  const auto normal = NormalDistribution<T>::Make(0, 1);
  std::vector<T> x(kDim);
  for (int trial = 0; trial < 100; ++trial) {
    ASSERT_TRUE(d->Sample(g, std::span<T>(x)).ok());
    std::vector<long double> z(kDim);
    for (long double& v : z) {
      v = normal->Sample(copy);
    }
    for (std::size_t i = 0; i < kDim; ++i) {
      long double ref = kMean[i];
      long double scale = std::fabs(ref);
      for (std::size_t j = 0; j <= i; ++j) {
        ref += l[(i * kDim) + j] * z[j];
        scale += std::fabs(l[(i * kDim) + j] * z[j]);
      }
      // Factor rounding (eps) and kDim + 1 rounded operations.
      EXPECT_LE(std::fabs(static_cast<long double>(x[i]) - ref),
                (kDim + 2) * eps * scale);
    }
  }
}

TYPED_TEST(RealDistributions, MultivariateNormalHasItsMeanAndCovariance) {
  using T = TypeParam;
  const auto d =
      MultivariateNormalDistribution<T>::Make(As<T>(kMean), As<T>(kCovariance));
  Philox4x32 g(31);
  const std::size_t n = 200000;
  std::vector<long double> sum(kDim, 0);
  std::vector<long double> product(kDim * kDim, 0);
  std::vector<T> x(kDim);
  for (std::size_t s = 0; s < n; ++s) {
    ASSERT_TRUE(d->Sample(g, std::span<T>(x)).ok());
    for (std::size_t i = 0; i < kDim; ++i) {
      sum[i] += x[i];
      for (std::size_t j = 0; j < kDim; ++j) {
        product[(i * kDim) + j] +=
            (static_cast<long double>(x[i]) - kMean[i]) * (x[j] - kMean[j]);
      }
    }
  }
  const auto count = static_cast<long double>(n);
  for (std::size_t i = 0; i < kDim; ++i) {
    // Six standard errors of the mean, sqrt(Sigma_ii / n).
    EXPECT_LE(std::fabs((sum[i] / count) - kMean[i]),
              6 * std::sqrt(kCovariance[(i * kDim) + i] / count));
    for (std::size_t j = 0; j < kDim; ++j) {
      // The variance of (x_i - mu_i)(x_j - mu_j) is Sigma_ii Sigma_jj +
      // Sigma_ij^2 for a normal vector.
      const long double sij = kCovariance[(i * kDim) + j];
      const long double var =
          (kCovariance[(i * kDim) + i] * kCovariance[(j * kDim) + j]) +
          (sij * sij);
      EXPECT_LE(std::fabs((product[(i * kDim) + j] / count) - sij),
                6 * std::sqrt(var / count));
    }
  }
}

TYPED_TEST(RealDistributions, MultivariateNormalRefusesBadInput) {
  using T = TypeParam;
  const std::vector<T> one = {0};
  const std::vector<T> two = {0, 0};
  const T nan = std::numeric_limits<T>::quiet_NaN();
  using M = MultivariateNormalDistribution<T>;
  EXPECT_EQ(M::Make({}, {}).status().code(), ErrorCode::kShape);
  EXPECT_EQ(M::Make(two, std::vector<T>{1, 0, 1}).status().code(),
            ErrorCode::kShape);
  EXPECT_EQ(M::Make(two, std::vector<T>{1, 0, 0, 1, 0}).status().code(),
            ErrorCode::kShape);
  for (const std::vector<T>& cov :
       {std::vector<T>{1, 0.5, 0.4, 1}, std::vector<T>{1, 2, 2, 1},
        std::vector<T>{1, 1, 1, 1}, std::vector<T>{0, 0, 0, 1},
        std::vector<T>{1, nan, nan, 1}, std::vector<T>{-1, 0, 0, 1}}) {
    EXPECT_EQ(M::Make(two, cov).status().code(), ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(M::Make(std::vector<T>{nan, 0}, std::vector<T>{1, 0, 0, 1})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(M::Make(one, std::vector<T>{2}).ok());
  // A wrong output size draws and writes nothing.
  const auto d = M::Make(two, std::vector<T>{1, 0, 0, 1});
  Philox4x32 g(1);
  const Philox4x32::State before = g.state();
  std::vector<T> out = {7, 7, 7};
  EXPECT_EQ(d->Sample(g, std::span<T>(out)).code(), ErrorCode::kShape);
  EXPECT_EQ(out, (std::vector<T>{7, 7, 7}));
  EXPECT_EQ(g.state().counter.words[0], before.counter.words[0]);
  EXPECT_EQ(g.state().used, before.used);
}

TYPED_TEST(RealDistributions, SphereHasUnitNormsAndUniformMarginals) {
  using T = TypeParam;
  const long double eps = std::numeric_limits<T>::epsilon();
  // d = 1: the points are -1 and +1, each with probability 1/2.
  const auto line = UnitSphereDistribution<T>::Make(1);
  ASSERT_TRUE(line.ok());
  Philox4x32 g(40);
  std::vector<T> x1(1);
  double positive = 0;
  for (std::size_t i = 0; i < kSamples; ++i) {
    ASSERT_TRUE(line->Sample(g, std::span<T>(x1)).ok());
    ASSERT_TRUE(x1[0] == T{1} || x1[0] == T{-1});
    positive += x1[0] > 0 ? 1 : 0;
  }
  EXPECT_LE(std::fabs((positive / kSamples) - 0.5),
            6 * 0.5 / std::sqrt(1.0 * kSamples));
  // d = 2: the angle is uniform; d = 3: the last coordinate is uniform on
  // [-1, 1] (Archimedes); d = 10: E[x_i^2] = 1/10.
  for (const index_t dim : {2, 3, 10}) {
    const auto sphere = UnitSphereDistribution<T>::Make(dim);
    ASSERT_EQ(sphere->dimension(), dim);
    std::vector<T> x(static_cast<std::size_t>(dim));
    std::vector<T> marginal;
    long double squares = 0;
    for (std::size_t i = 0; i < kSamples; ++i) {
      ASSERT_TRUE(sphere->Sample(g, std::span<T>(x)).ok());
      long double norm2 = 0;
      for (const T v : x) {
        norm2 += static_cast<long double>(v) * v;
      }
      // Each coordinate is rounded once from the exact quotient.
      ASSERT_LE(std::fabs(std::sqrt(norm2) - 1), (dim + 1) * eps);
      squares += static_cast<long double>(x[0]) * x[0];
      marginal.push_back(dim == 2 ? static_cast<T>(std::atan2(x[1], x[0]))
                                  : x[static_cast<std::size_t>(dim) - 1]);
    }
    if (dim == 2) {
      ExpectKs(marginal, [](long double a) {
        return (a + std::numbers::pi_v<long double>) /
               (2 * std::numbers::pi_v<long double>);
      });
    } else if (dim == 3) {
      ExpectKs(marginal, [](long double z) { return (z + 1) / 2; });
    } else {
      // x_1^2 is Beta(1/2, 9/2): variance (1/2)(9/2)/(5^2 * 6) = 0.015.
      EXPECT_LE(std::fabs((squares / kSamples) - 0.1L),
                6 * std::sqrt(0.015L / kSamples));
    }
  }
  EXPECT_EQ(UnitSphereDistribution<T>::Make(0).status().code(),
            ErrorCode::kInvalidArgument);
  std::vector<T> wrong(2, T{7});
  Philox4x32 h(1);
  EXPECT_EQ(
      UnitSphereDistribution<T>::Make(3)->Sample(h, std::span<T>(wrong)).code(),
      ErrorCode::kShape);
  EXPECT_EQ(wrong, (std::vector<T>(2, T{7})));
  EXPECT_EQ(h.state().used, Philox4x32(1).state().used);
}

}  // namespace
}  // namespace imce::internal_random_test
