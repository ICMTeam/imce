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

// The significance level of every statistical test: with a correct sampler
// a test fails with probability at most 1e-6 (the seeds are fixed, so the
// outcome is reproducible).
inline constexpr double kSignificance = 1e-6;

// The Dvoretzky-Kiefer-Wolfowitz bound with Massart's constant: for n
// independent samples of a continuous distribution with CDF F,
// P(sup |F_n - F| > e) <= 2 exp(-2 n e^2); the e at which this equals
// kSignificance.
inline double KsThreshold(std::size_t n) {
  return std::sqrt(std::log(2 / kSignificance) / (2 * static_cast<double>(n)));
}

// sup_x |F_n(x) - F(x)| of the samples against the CDF `cdf`, evaluated in
// long double.
template <class T>
long double KsStatistic(std::vector<T> samples,
                        const std::function<long double(long double)>& cdf) {
  std::sort(samples.begin(), samples.end());
  const auto n = static_cast<long double>(samples.size());
  long double worst = 0;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const long double f = cdf(static_cast<long double>(samples[i]));
    worst =
        std::max({worst, std::fabs((static_cast<long double>(i + 1) / n) - f),
                  std::fabs(f - (static_cast<long double>(i) / n))});
  }
  return worst;
}

// The upper quantile of the chi-square distribution with k degrees of
// freedom at kSignificance, by the Wilson-Hilferty approximation with
// z = 4.7534 (the standard normal quantile of 1 - 1e-6).
inline double ChiSquareThreshold(std::size_t k) {
  const double z = 4.7534;
  const double kk = static_cast<double>(k);
  const double a = 2 / (9 * kk);
  return kk * std::pow(1 - a + (z * std::sqrt(a)), 3);
}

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
