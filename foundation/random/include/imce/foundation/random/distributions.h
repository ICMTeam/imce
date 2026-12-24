// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Distributions drawn from any RandomEngine: uniform reals and
 *   integers, normal, exponential, gamma, Poisson, multivariate normal and
 *   uniform on the unit sphere.
 *
 * UniformUnit<T>(g) is the base of the real distributions: `float` takes
 * the top 24 bits of one 32-bit output (or of one 64-bit output) times
 * @f$2^{-24}@f$, `double` the top 53 bits of one 64-bit output, or of the
 * 64-bit word made of two 32-bit outputs (the first one the high half),
 * times @f$2^{-53}@f$. Both are exact and lie in @f$[0, 1)@f$.
 *
 * UniformUnit and the distributions are host code. Each distribution is
 * made by a factory, which refuses parameters outside its domain with
 * ErrorCode::kInvalidArgument, and draws with `Sample(g)`:
 *
 * - UniformDistribution: @f$a + (b - a) U@f$ for finite @f$a < b@f$ with
 *   @f$b - a@f$ finite; a value that rounds to @f$b@f$ is replaced by the
 *   largest value below @f$b@f$, so samples lie in @f$[a, b)@f$.
 * - UniformIntDistribution: an integer of @f$[l, h]@f$, each with
 *   probability @f$1/(h - l + 1)@f$, by rejection: 64-bit words (two
 *   outputs of a 32-bit engine, the first the high half) masked to the
 *   bits of @f$h - l@f$ until one is at most @f$h - l@f$.
 * - NormalDistribution: Box–Muller, @f$\mu + \sigma \sqrt{-2 \ln(1 - U_1)}
 *   \cos(2 \pi U_2)@f$ from two uniforms, for finite @f$\mu@f$ and finite
 *   @f$\sigma > 0@f$; @f$|z|@f$ is at most
 *   @f$\sqrt{2 \cdot 24 \ln 2} \approx 5.8@f$ for `float` and
 *   @f$\sqrt{2 \cdot 53 \ln 2} \approx 8.6@f$ for `double`; the standard
 *   normal @f$z@f$ is formed first and @f$\mu + \sigma z@f$ with one
 *   rounding (fused multiply-add).
 * - ExponentialDistribution: @f$-\ln(1 - U)/\lambda@f$ for finite
 *   @f$\lambda > 0@f$.
 * - GammaDistribution: Marsaglia and Tsang ("A simple method for
 *   generating gamma variables", ACM TOMS 26, 2000) for shape
 *   @f$k \ge 1@f$; for @f$k < 1@f$ a gamma variable of shape @f$k + 1@f$
 *   times @f$(1 - U)^{1/k}@f$ (formed without an intermediate overflow or
 *   underflow); times the scale. Shape and scale finite and
 *   positive.
 * - PoissonDistribution: inversion by sequential search for a mean below
 *   10, otherwise the transformed rejection PTRS of Hörmann ("The
 *   transformed rejection method for generating Poisson random
 *   variables", Insurance: Mathematics and Economics 12, 1993); the mean
 *   finite, positive and at most kPoissonMaxMean, computed in `double`.
 * - MultivariateNormalDistribution: @f$\mu + L z@f$ with @f$L@f$ the
 *   Cholesky factor of a symmetric positive definite covariance (computed
 *   in `long double` by the factory, which refuses a matrix that is not
 *   symmetric or whose factorisation meets a pivot that is not positive)
 *   and @f$z@f$ standard normals drawn in order.
 * - UnitSphereDistribution: @f$z / \|z\|@f$ for @f$d@f$ standard normals
 *   @f$z@f$ (drawn again when @f$\|z\| = 0@f$), uniform on the unit
 *   sphere @f$S^{d-1}@f$ of @f$\mathbb{R}^d@f$, @f$d \ge 1@f$.
 *
 * The number of engine outputs a sample takes is fixed for the uniform,
 * normal and exponential distributions and depends on the draws for the
 * others (rejection). Samples are reproducible: the same engine state and
 * parameters give the same samples on the same platform; the elementary
 * functions of the standard library may round differently on other
 * platforms.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RANDOM_DISTRIBUTIONS_H_
#define IMCE_FOUNDATION_RANDOM_DISTRIBUTIONS_H_

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/engines.h"

namespace imce {

/**
 * @brief The real types of the distributions and sequences: `float` and
 *   `double`.
 * @ingroup imce_foundation
 */
template <class T>
concept RandomReal = std::same_as<T, float> || std::same_as<T, double>;

namespace internal_random_distributions {

/**
 * @brief A 64-bit word from `g`: one output of a 64-bit engine, or two of a
 *   32-bit engine, the first the high half.
 * @tparam G A RandomEngine.
 * @param[in,out] g The engine.
 * @return The word.
 * @ingroup imce_foundation
 */
template <RandomEngine G>
constexpr std::uint64_t Next64(G& g) {
  if constexpr (std::same_as<typename G::result_type, std::uint64_t>) {
    return g();
  } else {
    const std::uint64_t high = g();
    return (high << 32U) | g();
  }
}

/**
 * @brief Whether `x` is finite and positive.
 * @param[in] x A value.
 * @return The test.
 * @ingroup imce_foundation
 */
template <RandomReal T>
bool FinitePositive(T x) {
  return std::isfinite(x) && x > 0;
}

}  // namespace internal_random_distributions

/**
 * @brief A uniform value of @f$[0, 1)@f$ (see the file): the top 24
 *   (`float`) or 53 (`double`) bits of the engine's next word times
 *   @f$2^{-24}@f$ or @f$2^{-53}@f$.
 * @tparam T A RandomReal.
 * @tparam G A RandomEngine.
 * @param[in,out] g The engine.
 * @return The value.
 * @ingroup imce_foundation
 */
template <RandomReal T, RandomEngine G>
constexpr T UniformUnit(G& g) {
  if constexpr (std::same_as<T, float>) {
    if constexpr (std::same_as<typename G::result_type, std::uint32_t>) {
      return static_cast<float>(g() >> 8U) * 0x1p-24F;
    } else {
      return static_cast<float>(g() >> 40U) * 0x1p-24F;
    }
  } else {
    return static_cast<double>(internal_random_distributions::Next64(g) >>
                               11U) *
           0x1p-53;
  }
}

/**
 * @brief The uniform distribution on @f$[a, b)@f$ (see the file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class UniformDistribution {
 public:
  /**
   * @brief The distribution on @f$[a, b)@f$.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] a The lower end.
   * @param[in] b The upper end.
   * @return The distribution, or ErrorCode::kInvalidArgument unless
   *   @f$a < b@f$ and @f$a@f$, @f$b@f$ and @f$b - a@f$ are finite.
   */
  template <class Self = UniformDistribution>
  [[nodiscard]] static Result<Self> Make(T a, T b) {
    if (!std::isfinite(a) || !std::isfinite(b) || !(a < b) ||
        !std::isfinite(b - a)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a uniform distribution needs finite a < b with b - a "
                    "finite");
    }
    return UniformDistribution(a, b);
  }

  /**
   * @brief One sample.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return A value of @f$[a, b)@f$.
   */
  template <RandomEngine G>
  [[nodiscard]] T Sample(G& g) const {
    const T x = a_ + ((b_ - a_) * UniformUnit<T>(g));
    return x < b_ ? x : std::nextafter(b_, a_);
  }

  /**
   * @brief The lower end.
   * @return @f$a@f$.
   */
  [[nodiscard]] T a() const { return a_; }

  /**
   * @brief The upper end.
   * @return @f$b@f$.
   */
  [[nodiscard]] T b() const { return b_; }

 private:
  UniformDistribution(T a, T b) : a_(a), b_(b) {}
  T a_;
  T b_;
};

/**
 * @brief The uniform distribution on the integers of @f$[l, h]@f$ (see the
 *   file).
 * @ingroup imce_foundation
 */
class UniformIntDistribution {
 public:
  /**
   * @brief The distribution on @f$[l, h]@f$.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] low @f$l@f$.
   * @param[in] high @f$h@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument when
   *   @f$l > h@f$.
   */
  template <class Self = UniformIntDistribution>
  [[nodiscard]] static Result<Self> Make(std::int64_t low, std::int64_t high) {
    if (low > high) {
      return Status(ErrorCode::kInvalidArgument,
                    "a uniform integer distribution needs low <= high");
    }
    return UniformIntDistribution(low, high);
  }

  /**
   * @brief One sample.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return An integer of @f$[l, h]@f$.
   */
  template <RandomEngine G>
  [[nodiscard]] std::int64_t Sample(G& g) const {
    const std::uint64_t span =
        static_cast<std::uint64_t>(high_) - static_cast<std::uint64_t>(low_);
    std::uint64_t mask = span;
    for (unsigned shift = 1; shift < 64; shift <<= 1U) {
      mask |= mask >> shift;
    }
    std::uint64_t x = internal_random_distributions::Next64(g) & mask;
    while (x > span) {
      x = internal_random_distributions::Next64(g) & mask;
    }
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(low_) + x);
  }

 private:
  UniformIntDistribution(std::int64_t low, std::int64_t high)
      : low_(low), high_(high) {}
  std::int64_t low_;
  std::int64_t high_;
};

/**
 * @brief The normal distribution @f$N(\mu, \sigma^2)@f$ (Box–Muller; see the
 *   file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class NormalDistribution {
 public:
  /**
   * @brief The distribution of mean `mean` and standard deviation `stddev`.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] mean @f$\mu@f$.
   * @param[in] stddev @f$\sigma@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument unless
   *   @f$\mu@f$ is finite and @f$\sigma@f$ finite and positive.
   */
  template <class Self = NormalDistribution>
  [[nodiscard]] static Result<Self> Make(T mean, T stddev) {
    if (!std::isfinite(mean) ||
        !internal_random_distributions::FinitePositive(stddev)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a normal distribution needs a finite mean and a finite "
                    "positive standard deviation");
    }
    return NormalDistribution(mean, stddev);
  }

  /**
   * @brief One sample, from two uniforms.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return The value.
   */
  template <RandomEngine G>
  [[nodiscard]] T Sample(G& g) const {
    const T u1 = T{1} - UniformUnit<T>(g);
    const T u2 = UniformUnit<T>(g);
    const T radius = std::sqrt(T{-2} * std::log(u1));
    const T z = radius * std::cos(T{2} * std::numbers::pi_v<T> * u2);
    return std::fma(stddev_, z, mean_);
  }

 private:
  NormalDistribution(T mean, T stddev) : mean_(mean), stddev_(stddev) {}
  T mean_;
  T stddev_;
};

/**
 * @brief The exponential distribution of rate @f$\lambda@f$ (see the file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class ExponentialDistribution {
 public:
  /**
   * @brief The distribution of rate `rate`.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] rate @f$\lambda@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument unless the
   *   rate is finite and positive.
   */
  template <class Self = ExponentialDistribution>
  [[nodiscard]] static Result<Self> Make(T rate) {
    if (!internal_random_distributions::FinitePositive(rate)) {
      return Status(ErrorCode::kInvalidArgument,
                    "an exponential distribution needs a finite positive "
                    "rate");
    }
    return ExponentialDistribution(rate);
  }

  /**
   * @brief One sample, from one uniform.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return The value, at least 0.
   */
  template <RandomEngine G>
  [[nodiscard]] T Sample(G& g) const {
    return -std::log(T{1} - UniformUnit<T>(g)) / rate_;
  }

 private:
  explicit ExponentialDistribution(T rate) : rate_(rate) {}
  T rate_;
};

/**
 * @brief The gamma distribution of shape @f$k@f$ and scale @f$\theta@f$
 *   (Marsaglia–Tsang; see the file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class GammaDistribution {
 public:
  /**
   * @brief The distribution of shape `shape` and scale `scale`.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] shape @f$k@f$.
   * @param[in] scale @f$\theta@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument unless both
   *   are finite and positive.
   */
  template <class Self = GammaDistribution>
  [[nodiscard]] static Result<Self> Make(T shape, T scale) {
    if (!internal_random_distributions::FinitePositive(shape) ||
        !internal_random_distributions::FinitePositive(scale)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a gamma distribution needs a finite positive shape and "
                    "scale");
    }
    return GammaDistribution(shape, scale);
  }

  /**
   * @brief One sample.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return The value, at least 0.
   */
  template <RandomEngine G>
  [[nodiscard]] T Sample(G& g) const {
    if (shape_ >= T{1}) {
      return scale_ * MarsagliaTsang(g, shape_);
    }
    const T boosted = MarsagliaTsang(g, shape_ + T{1});
    const T u = T{1} - UniformUnit<T>(g);
    return Corrected(boosted, u);
  }

 private:
  GammaDistribution(T shape, T scale) : shape_(shape), scale_(scale) {}

  // scale * boosted * u^(1/shape) without an intermediate overflow or
  // underflow: the mantissas of boosted and scale times 2^f, with
  // f = e - floor(e) for e = log2(u) / shape, scaled once by ldexp by the
  // sum of the exponents.
  [[nodiscard]] T Corrected(T boosted, T u) const {
    // Below -2^20 the result underflows to zero whatever the mantissas; the
    // comparison before the division keeps it from overflowing.
    constexpr T kLowest = -T{1048576};
    const T log_u = std::log2(u);
    const T exponent = log_u < kLowest * shape_ ? kLowest : log_u / shape_;
    const T whole = std::floor(exponent);
    int boosted_exponent = 0;
    int scale_exponent = 0;
    const T boosted_mantissa = std::frexp(boosted, &boosted_exponent);
    const T scale_mantissa = std::frexp(scale_, &scale_exponent);
    const T mantissa = boosted_mantissa * scale_mantissa *
                       std::exp2(exponent < kLowest ? T{0} : exponent - whole);
    return std::ldexp(
        mantissa, boosted_exponent + scale_exponent + static_cast<int>(whole));
  }

  // A gamma variable of shape k >= 1 and scale 1.
  template <RandomEngine G>
  static T MarsagliaTsang(G& g, T k) {
    const NormalDistribution<T> normal = *NormalDistribution<T>::Make(0, 1);
    const T d = k - (T{1} / T{3});
    const T c = T{1} / std::sqrt(T{9} * d);
    for (;;) {
      const T x = normal.Sample(g);
      T v = T{1} + (c * x);
      if (v <= 0) {
        continue;
      }
      v = v * v * v;
      const T u = UniformUnit<T>(g);
      const T x2 = x * x;
      if (u < T{1} - (T{0.0331} * x2 * x2)) {
        return d * v;
      }
      if (u > 0 &&
          std::log(u) < (T{0.5} * x2) + (d * (T{1} - v + std::log(v)))) {
        return d * v;
      }
    }
  }

  T shape_;
  T scale_;
};

/**
 * @brief The largest mean of PoissonDistribution, @f$10^9@f$.
 * @ingroup imce_foundation
 */
inline constexpr double kPoissonMaxMean = 1e9;

/**
 * @brief The Poisson distribution of mean @f$\mu@f$ (inversion below 10,
 *   PTRS above; see the file).
 * @ingroup imce_foundation
 */
class PoissonDistribution {
 public:
  /**
   * @brief The distribution of mean `mean`.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] mean @f$\mu@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument unless
   *   @f$0 < \mu \le@f$ kPoissonMaxMean.
   */
  template <class Self = PoissonDistribution>
  [[nodiscard]] static Result<Self> Make(double mean) {
    if (!(mean > 0) || !(mean <= kPoissonMaxMean)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Poisson distribution needs 0 < mean <= 1e9");
    }
    return PoissonDistribution(mean);
  }

  /**
   * @brief One sample.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @return A count, at least 0.
   */
  template <RandomEngine G>
  [[nodiscard]] std::int64_t Sample(G& g) const {
    constexpr double kInversionBelow = 10;
    return mean_ < kInversionBelow ? Inversion(g) : Ptrs(g);
  }

 private:
  explicit PoissonDistribution(double mean) : mean_(mean) {}

  // Sequential search: the smallest k with U < F(k); a cumulative sum that
  // stops growing (rounding) ends the search.
  template <RandomEngine G>
  std::int64_t Inversion(G& g) const {
    const double u = UniformUnit<double>(g);
    std::int64_t k = 0;
    double p = std::exp(-mean_);
    double cumulative = p;
    while (u >= cumulative) {
      ++k;
      p *= mean_ / static_cast<double>(k);
      const double next = cumulative + p;
      if (next == cumulative) {
        break;
      }
      cumulative = next;
    }
    return k;
  }

  // PTRS (Hörmann 1993), as in his paper's algorithm; a pair with u = -1/2,
  // or with v = 0 where log(v) is needed, is drawn again (the fast
  // acceptance step does not use log(v) and accepts v = 0).
  template <RandomEngine G>
  std::int64_t Ptrs(G& g) const {
    const double root = std::sqrt(mean_);
    const double b = 0.931 + (2.53 * root);
    const double a = -0.059 + (0.02483 * b);
    const double inverse_alpha = 1.1239 + (1.1328 / (b - 3.4));
    const double v_r = 0.9277 - (3.6224 / (b - 2));
    const double log_mean = std::log(mean_);
    for (;;) {
      const double u = UniformUnit<double>(g) - 0.5;
      const double v = UniformUnit<double>(g);
      const double us = 0.5 - std::fabs(u);
      if (us <= 0) {
        continue;  // u = -1/2: the transformation is not defined
      }
      const double k = std::floor(((((2 * a) / us) + b) * u) + mean_ + 0.43);
      if (us >= 0.07 && v <= v_r) {
        return static_cast<std::int64_t>(k);
      }
      if (k < 0 || (us < 0.013 && v > us)) {
        continue;
      }
      if (v <= 0) {
        continue;  // log(0); this pair is drawn again
      }
      const double left =
          std::log(v) + std::log(inverse_alpha) - std::log((a / (us * us)) + b);
      if (left <= -mean_ + (k * log_mean) - LogFactorial(k)) {
        return static_cast<std::int64_t>(k);
      }
    }
  }

  // ln k! for a whole k >= 0: the sum of logarithms below 16, else
  // Stirling's series to the term 1/(1260 x^5) in x = k + 1, whose
  // truncation error is below 1/(1680 x^7) < 2e-12. (std::lgamma is not
  // thread-safe: it may write signgam.)
  static double LogFactorial(double k) {
    constexpr double kSeriesFrom = 16;
    if (k < kSeriesFrom) {
      double sum = 0;
      for (int j = 2; j <= static_cast<int>(k); ++j) {
        sum += std::log(static_cast<double>(j));
      }
      return sum;
    }
    const double x = k + 1;
    const double r = 1 / (x * x);
    const double half_log_two_pi = 0.91893853320467274178;
    return ((x - 0.5) * std::log(x)) - x + half_log_two_pi +
           ((1 / x) * ((1.0 / 12) - (r * ((1.0 / 360) - (r / 1260)))));
  }

  double mean_;
};

/**
 * @brief The multivariate normal distribution @f$N(\mu, \Sigma)@f$ (see the
 *   file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class MultivariateNormalDistribution {
 public:
  /**
   * @brief The distribution of mean `mean` and covariance `covariance`.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] mean @f$\mu@f$, of @f$d \ge 1@f$ values.
   * @param[in] covariance @f$\Sigma@f$, @f$d \times d@f$, row by row.
   * @return The distribution; ErrorCode::kShape when `mean` is empty or
   *   `covariance` does not hold @f$d^2@f$ values;
   *   ErrorCode::kInvalidArgument when a value is not finite, @f$\Sigma@f$
   *   is not exactly symmetric, or its Cholesky factorisation in
   *   `long double` meets a pivot that is not positive.
   */
  template <class Self = MultivariateNormalDistribution>
  [[nodiscard]] static Result<Self> Make(std::span<const T> mean,
                                         std::span<const T> covariance) {
    const std::size_t d = mean.size();
    if (d == 0 || covariance.size() / d != d || covariance.size() % d != 0) {
      return Status(ErrorCode::kShape,
                    "a multivariate normal needs d >= 1 means and a d x d "
                    "covariance");
    }
    for (std::size_t i = 0; i < d; ++i) {
      if (!std::isfinite(mean[i])) {
        return Status(ErrorCode::kInvalidArgument,
                      "a multivariate normal needs finite values");
      }
      for (std::size_t j = 0; j < d; ++j) {
        const T value = covariance[(i * d) + j];
        if (!std::isfinite(value) || value != covariance[(j * d) + i]) {
          return Status(ErrorCode::kInvalidArgument,
                        "a multivariate normal needs a finite symmetric "
                        "covariance");
        }
      }
    }
    std::vector<T> factor(d * d, T{0});
    if (!Cholesky(covariance, d, factor)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the covariance is not positive definite");
    }
    return MultivariateNormalDistribution(
        std::vector<T>(mean.begin(), mean.end()), std::move(factor));
  }

  /**
   * @brief One sample, from @f$d@f$ standard normals drawn in order.
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @param[out] out The @f$d@f$ values.
   * @return OK, or ErrorCode::kShape (nothing drawn or written) when `out`
   *   does not hold @f$d@f$ values.
   */
  template <RandomEngine G>
  [[nodiscard]] Status Sample(G& g, std::span<T> out) const {
    const std::size_t d = mean_.size();
    if (out.size() != d) {
      return Status(ErrorCode::kShape,
                    "the output must hold one value per dimension");
    }
    const NormalDistribution<T> normal = *NormalDistribution<T>::Make(0, 1);
    std::vector<T> z(d);
    for (T& value : z) {
      value = normal.Sample(g);
    }
    for (std::size_t i = 0; i < d; ++i) {
      T sum = mean_[i];
      for (std::size_t j = 0; j <= i; ++j) {
        sum += factor_[(i * d) + j] * z[j];
      }
      out[i] = sum;
    }
    return Status::Ok();
  }

  /**
   * @brief The dimension.
   * @return @f$d@f$.
   */
  [[nodiscard]] std::size_t dimension() const { return mean_.size(); }

  /**
   * @brief The Cholesky factor @f$L@f$ (lower triangular, row by row,
   *   rounded to T).
   * @return The @f$d^2@f$ values.
   */
  [[nodiscard]] std::span<const T> factor() const { return factor_; }

 private:
  MultivariateNormalDistribution(std::vector<T> mean, std::vector<T> factor)
      : mean_(std::move(mean)), factor_(std::move(factor)) {}

  // The lower Cholesky factor of the d x d matrix a, in long double, rounded
  // to T; false when a pivot is not positive.
  static bool Cholesky(std::span<const T> a, std::size_t d,
                       std::vector<T>& out) {
    std::vector<long double> l(d * d, 0.0L);
    for (std::size_t j = 0; j < d; ++j) {
      long double pivot = a[(j * d) + j];
      for (std::size_t k = 0; k < j; ++k) {
        pivot -= l[(j * d) + k] * l[(j * d) + k];
      }
      if (!(pivot > 0)) {
        return false;
      }
      l[(j * d) + j] = std::sqrt(pivot);
      for (std::size_t i = j + 1; i < d; ++i) {
        long double sum = a[(i * d) + j];
        for (std::size_t k = 0; k < j; ++k) {
          sum -= l[(i * d) + k] * l[(j * d) + k];
        }
        l[(i * d) + j] = sum / l[(j * d) + j];
      }
    }
    for (std::size_t i = 0; i < d * d; ++i) {
      out[i] = static_cast<T>(l[i]);
    }
    return true;
  }

  std::vector<T> mean_;
  std::vector<T> factor_;
};

/**
 * @brief The uniform distribution on the unit sphere @f$S^{d-1}@f$ of
 *   @f$\mathbb{R}^d@f$ (see the file).
 * @tparam T A RandomReal.
 * @ingroup imce_foundation
 */
template <RandomReal T>
class UnitSphereDistribution {
 public:
  /**
   * @brief The distribution on the sphere of @f$\mathbb{R}^d@f$.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] dimension @f$d@f$.
   * @return The distribution, or ErrorCode::kInvalidArgument when
   *   @f$d < 1@f$.
   */
  template <class Self = UnitSphereDistribution>
  [[nodiscard]] static Result<Self> Make(index_t dimension) {
    if (dimension < 1) {
      return Status(ErrorCode::kInvalidArgument,
                    "a sphere needs a dimension of at least 1");
    }
    return UnitSphereDistribution(dimension);
  }

  /**
   * @brief One point: @f$d@f$ standard normals drawn in order, divided by
   *   their norm (computed in `double`).
   * @tparam G A RandomEngine.
   * @param[in,out] g The engine.
   * @param[out] out The @f$d@f$ coordinates.
   * @return OK, or ErrorCode::kShape (nothing drawn or written) when `out`
   *   does not hold @f$d@f$ values.
   */
  template <RandomEngine G>
  [[nodiscard]] Status Sample(G& g, std::span<T> out) const {
    if (out.size() != static_cast<std::size_t>(dimension_)) {
      return Status(ErrorCode::kShape,
                    "the output must hold one value per dimension");
    }
    const NormalDistribution<T> normal = *NormalDistribution<T>::Make(0, 1);
    for (;;) {
      double squares = 0;
      for (T& value : out) {
        value = normal.Sample(g);
        squares += static_cast<double>(value) * static_cast<double>(value);
      }
      if (squares > 0) {
        const double norm = std::sqrt(squares);
        for (T& value : out) {
          value = static_cast<T>(static_cast<double>(value) / norm);
        }
        return Status::Ok();
      }
    }
  }

  /**
   * @brief The dimension of the space.
   * @return @f$d@f$.
   */
  [[nodiscard]] index_t dimension() const { return dimension_; }

 private:
  explicit UnitSphereDistribution(index_t dimension) : dimension_(dimension) {}
  index_t dimension_;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_RANDOM_DISTRIBUTIONS_H_
