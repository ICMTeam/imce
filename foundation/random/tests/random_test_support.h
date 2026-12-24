// SPDX-License-Identifier: Apache-2.0
// Shared by the tests of foundation/random (CTX-F-RANDOM): the build's
// memory spaces, scripted engines whose outputs a test chooses, and the
// statistical tests with their thresholds. The thresholds are computed from
// the sample size and a significance level, never from the code under test.
#ifndef IMCE_FOUNDATION_RANDOM_TESTS_RANDOM_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_RANDOM_TESTS_RANDOM_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_random_test {

#ifdef IMCE_RANDOM_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

inline std::vector<MemorySpace> Spaces() {
  std::vector<MemorySpace> spaces{MemorySpace::kHost};
  if (kDeviceBuild) {
    spaces.push_back(MemorySpace::kDevice);
  }
  return spaces;
}

// An engine that returns the given words in turn (then again from the
// first) and counts its calls: a test fixes the uniforms a sampler sees.
template <class Word>
class Scripted {
 public:
  using result_type = Word;
  explicit Scripted(std::vector<Word> words) : words_(std::move(words)) {}
  static constexpr Word min() { return 0; }
  static constexpr Word max() { return static_cast<Word>(~Word{0}); }
  Word operator()() {
    const Word w = words_[calls_ % words_.size()];
    ++calls_;
    return w;
  }
  [[nodiscard]] std::size_t calls() const { return calls_; }

 private:
  std::vector<Word> words_;
  std::size_t calls_ = 0;
};

// The significance level of the statistical tests: with a correct sampler a
// Kolmogorov-Smirnov test fails with probability at most 1e-6, a chi-square
// test with probability about 1e-6 (its quantile is asymptotic), and a
// six-standard-error moment test with probability about 2e-9 (normal limit).
// The seeds are fixed, so the outcome is reproducible.
inline constexpr double kSignificance = 1e-6;

// The Dvoretzky-Kiefer-Wolfowitz bound with Massart's constant: for n
// independent samples of a continuous distribution with CDF F,
// P(sup |F_n - F| > e) <= 2 exp(-2 n e^2); the e at which this equals
// kSignificance.
inline double KsThreshold(std::size_t n) {
  return std::sqrt(std::log(2 / kSignificance) / (2 * static_cast<double>(n)));
}

// sup_x |F_n(x) - F(x)| of the samples against the CDF `cdf`, evaluated in
// long double; infinity when a sample or a CDF value is not finite.
template <class T>
long double KsStatistic(std::vector<T> samples,
                        const std::function<long double(long double)>& cdf) {
  // A sample or CDF value that is not finite is never within any threshold.
  for (const T x : samples) {
    if (!std::isfinite(x)) {
      return std::numeric_limits<long double>::infinity();
    }
  }
  std::sort(samples.begin(), samples.end());
  const auto n = static_cast<long double>(samples.size());
  long double worst = 0;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const long double f = cdf(static_cast<long double>(samples[i]));
    if (!std::isfinite(f)) {
      return std::numeric_limits<long double>::infinity();
    }
    worst =
        std::max({worst, std::fabs((static_cast<long double>(i + 1) / n) - f),
                  std::fabs(f - (static_cast<long double>(i) / n))});
  }
  return worst;
}

// The regularised upper incomplete gamma function Q(a, x) for x > a + 1,
// by its continued fraction (modified Lentz), in long double.
inline long double UpperGamma(long double a, long double x) {
  constexpr long double kTiny = 1e-4000L;
  long double b = x + 1 - a;
  long double c = 1 / kTiny;
  long double d = 1 / b;
  long double h = d;
  for (int i = 1; i < 100000; ++i) {
    const long double an = -i * (i - a);
    b += 2;
    d = (an * d) + b;
    d = std::fabs(d) < kTiny ? kTiny : d;
    c = b + (an / c);
    c = std::fabs(c) < kTiny ? kTiny : c;
    d = 1 / d;
    const long double step = d * c;
    h *= step;
    if (std::fabs(step - 1) < 1e-18L) {
      break;
    }
  }
  return std::exp(-x + (a * std::log(x)) - std::lgamma(a)) * h;
}

// The upper kSignificance quantile q of the chi-square distribution with k
// degrees of freedom, Q(k/2, q/2) = kSignificance, by bisection (the
// quantile exceeds k + 2, where the continued fraction applies).
inline double ChiSquareThreshold(std::size_t k) {
  const auto kk = static_cast<long double>(k);
  long double low = kk + 2;
  long double high = kk + 200 + (20 * kk);
  for (int i = 0; i < 200; ++i) {
    const long double mid = (low + high) / 2;
    if (UpperGamma(kk / 2, mid / 2) > kSignificance) {
      low = mid;
    } else {
      high = mid;
    }
  }
  return static_cast<double>((low + high) / 2);
}

// The statistic below is compared with the quantile of its limiting
// chi-square distribution (every merged bin expects at least 5): the level
// of these tests is about kSignificance, not a finite-sample bound as for
// KsThreshold.
// The chi-square statistic of observed counts against expected
// probabilities (bins with expected count below 5 are merged into their
// neighbour first), and its degrees of freedom.
inline std::pair<double, std::size_t> ChiSquare(
    const std::vector<double>& counts, const std::vector<long double>& p,
    std::size_t n) {
  std::vector<double> observed;
  std::vector<long double> expected;
  double o = 0;
  long double e = 0;
  for (std::size_t i = 0; i < counts.size(); ++i) {
    o += counts[i];
    e += p[i] * static_cast<long double>(n);
    if (e >= 5) {
      observed.push_back(o);
      expected.push_back(e);
      o = 0;
      e = 0;
    }
  }
  if (!expected.empty()) {
    observed.back() += o;
    expected.back() += e;
  }
  double statistic = 0;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    const long double d = static_cast<long double>(observed[i]) - expected[i];
    statistic += static_cast<double>(d * d / expected[i]);
  }
  return {statistic, expected.empty() ? 0 : expected.size() - 1};
}

}  // namespace imce::internal_random_test

#endif  // IMCE_FOUNDATION_RANDOM_TESTS_RANDOM_TEST_SUPPORT_H_
