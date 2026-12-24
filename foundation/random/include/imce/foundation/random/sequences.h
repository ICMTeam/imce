// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Low-discrepancy point sets in @f$[0, 1)^d@f$: the Sobol and Halton
 *   sequences, the Hammersley set and Latin hypercube samples.
 *
 * - **SobolSequence** of @f$1 \le d \le@f$ kSobolMaxDimension dimensions
 *   with the direction numbers of Joe and Kuo ("Constructing Sobol
 *   sequences with better two-dimensional projections", SIAM J. Sci.
 *   Comput. 30, 2008; the file new-joe-kuo-6.21201, dimensions 2 to 1024;
 *   dimension 1 has every @f$m_k = 1@f$). Point @f$i@f$ is in Gray-code
 *   order, as in Joe and Kuo's program sobol.cc: coordinate @f$j@f$ is the
 *   XOR of the 32-bit direction numbers @f$v_{j,k}@f$ over the bits
 *   @f$k@f$ set in @f$i \oplus \lfloor i/2 \rfloor@f$, divided by
 *   @f$2^{32}@f$ (`double`, exact) or truncated to its top 24 bits
 *   (`float`, exact); point 0 is the origin. Indices below @f$2^{32}@f$.
 * - **HaltonSequence** of @f$1 \le d \le@f$ kHaltonMaxDimension
 *   dimensions: coordinate @f$j@f$ of point @f$i@f$ is the radical inverse
 *   @f$\phi_{p_j}(i)@f$ in the @f$j@f$-th prime @f$p_j@f$ (2, 3, 5, ...),
 *   the base-@f$p_j@f$ digits of @f$i@f$ mirrored about the radix point;
 *   point 0 is the origin. Indices below @f$2^{32}@f$. The value is
 *   formed as an integer quotient @f$N / p_j^n@f$ with both terms below
 *   @f$2^{53}@f$, so the `double` coordinate is the correctly rounded
 *   radical inverse; the `float` coordinate is that `double` rounded to
 *   `float`, and replaced by the largest `float` below 1 if it rounds to 1.
 * - **HammersleySet** of @f$n@f$ points (@f$1 \le n \le 2^{32}@f$) and
 *   @f$1 \le d \le@f$ kHaltonMaxDimension + 1 dimensions: point @f$i@f$ is
 *   @f$(i/n, \phi_2(i), \phi_3(i), \ldots)@f$, the first coordinate
 *   rounded as the Halton coordinates.
 * - **LatinHypercube** of @f$n@f$ points (@f$1 \le n \le@f$
 *   kLatinHypercubeMaxPoints) in @f$d \ge 1@f$ dimensions from an engine:
 *   for each dimension in turn, a uniformly random permutation @f$\pi@f$
 *   of @f$0, \ldots, n - 1@f$ (Fisher–Yates from the last position, with
 *   UniformIntDistribution), then for each point @f$i@f$ in turn the
 *   coordinate @f$(\pi(i) + U)/n@f$, moved to the nearest value of T in
 *   @f$[\pi(i)/n, (\pi(i) + 1)/n)@f$ when rounding left that interval, so
 *   that each of the @f$n@f$ intervals holds exactly one coordinate of each
 *   dimension.
 *
 * The point sets are host code. Their functions write a point (or the
 * points, row by row) into a span and refuse, writing nothing, with
 * ErrorCode::kShape a span of the wrong size, with ErrorCode::kIndex an
 * index outside the sequence or set, and with ErrorCode::kInvalidArgument
 * (in the factories) a dimension or number of points outside the ranges
 * above.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RANDOM_SEQUENCES_H_
#define IMCE_FOUNDATION_RANDOM_SEQUENCES_H_

#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/distributions.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/random/sobol_directions_internal.h"

namespace imce {

/**
 * @brief The largest dimension of SobolSequence, 1024.
 * @ingroup imce_foundation
 */
inline constexpr index_t kSobolMaxDimension = 1024;

/**
 * @brief The largest dimension of HaltonSequence, 1024 (the largest base is
 *   the 1024th prime, 8161).
 * @ingroup imce_foundation
 */
inline constexpr index_t kHaltonMaxDimension = 1024;

/**
 * @brief The largest number of points of LatinHypercube(), @f$2^{24}@f$.
 * @ingroup imce_foundation
 */
inline constexpr index_t kLatinHypercubeMaxPoints = index_t{1} << 24;

namespace internal_random_sequences {

/// Indices of the sequences are below this.
inline constexpr std::uint64_t kIndexLimit = std::uint64_t{1} << 32U;

/**
 * @brief The first `count` primes.
 * @param[in] count How many.
 * @return The primes in increasing order.
 * @ingroup imce_foundation
 */
inline std::vector<std::uint64_t> Primes(index_t count) {
  std::vector<std::uint64_t> primes;
  for (std::uint64_t candidate = 2; static_cast<index_t>(primes.size()) < count;
       ++candidate) {
    bool prime = true;
    for (const std::uint64_t p : primes) {
      if (p * p > candidate) {
        break;
      }
      if (candidate % p == 0) {
        prime = false;
        break;
      }
    }
    if (prime) {
      primes.push_back(candidate);
    }
  }
  return primes;
}

/**
 * @brief `numerator / denominator` (both below @f$2^{53}@f$, the quotient
 *   below 1) as T: the correctly rounded `double`, or for `float` that
 *   value rounded to `float` and kept below 1.
 * @param[in] numerator The numerator.
 * @param[in] denominator The denominator.
 * @return The value.
 * @ingroup imce_foundation
 */
template <RandomReal T>
T Quotient(std::uint64_t numerator, std::uint64_t denominator) {
  const double value =
      static_cast<double>(numerator) / static_cast<double>(denominator);
  if constexpr (std::same_as<T, float>) {
    const auto rounded = static_cast<float>(value);
    return rounded < 1.0F ? rounded : std::nextafter(1.0F, 0.0F);
  } else {
    return value;
  }
}

/**
 * @brief The radical inverse of `index` in `base` as T (see Quotient()).
 * @param[in] index The index, below @f$2^{32}@f$.
 * @param[in] base The base, at least 2 and below @f$2^{21}@f$.
 * @return @f$\phi_b(i)@f$.
 * @ingroup imce_foundation
 */
template <RandomReal T>
T RadicalInverse(std::uint64_t index, std::uint64_t base) {
  std::uint64_t numerator = 0;
  std::uint64_t denominator = 1;
  while (index != 0) {
    numerator = (numerator * base) + (index % base);
    denominator *= base;
    index /= base;
  }
  return Quotient<T>(numerator, denominator);
}

}  // namespace internal_random_sequences

/**
 * @brief The Sobol sequence with the Joe–Kuo direction numbers (see the
 *   file).
 * @ingroup imce_foundation
 */
class SobolSequence {
 public:
  /**
   * @brief The sequence of `dimensions` dimensions.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] dimensions @f$d@f$.
   * @return The sequence, or ErrorCode::kInvalidArgument unless
   *   @f$1 \le d \le@f$ kSobolMaxDimension.
   */
  template <class Self = SobolSequence>
  [[nodiscard]] static Result<Self> Make(index_t dimensions) {
    if (dimensions < 1 || dimensions > kSobolMaxDimension) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Sobol sequence has 1 to 1024 dimensions");
    }
    std::vector<std::uint32_t> directions(static_cast<std::size_t>(dimensions) *
                                          kBits);
    for (std::uint32_t k = 0; k < kBits; ++k) {
      directions[k] = std::uint32_t{1} << (kBits - 1 - k);
    }
    for (index_t j = 1; j < dimensions; ++j) {
      const auto& line =
          internal_random_sobol::kDirectionLines[static_cast<std::size_t>(j -
                                                                          1)];
      std::uint32_t* v = &directions[static_cast<std::size_t>(j) * kBits];
      const std::uint32_t s = line.degree;
      for (std::uint32_t k = 0; k < kBits; ++k) {
        if (k < s) {
          v[k] = line.initial[k] << (kBits - 1 - k);
          continue;
        }
        std::uint32_t value = v[k - s] ^ (v[k - s] >> s);
        for (std::uint32_t i = 1; i < s; ++i) {
          if (((line.coefficients >> (s - 1 - i)) & 1U) != 0) {
            value ^= v[k - i];
          }
        }
        v[k] = value;
      }
    }
    return SobolSequence(dimensions, std::move(directions));
  }

  /**
   * @brief Point `index`.
   * @tparam T A RandomReal.
   * @param[in] index The index, below @f$2^{32}@f$.
   * @param[out] out The @f$d@f$ coordinates.
   * @return OK; ErrorCode::kShape when `out` does not hold @f$d@f$ values;
   *   ErrorCode::kIndex when the index is not below @f$2^{32}@f$.
   */
  template <RandomReal T>
  [[nodiscard]] Status Point(std::uint64_t index, std::span<T> out) const {
    if (out.size() != static_cast<std::size_t>(dimensions_)) {
      return Status(ErrorCode::kShape,
                    "the output must hold one value per dimension");
    }
    if (index >= internal_random_sequences::kIndexLimit) {
      return Status(ErrorCode::kIndex, "a Sobol index is below 2^32");
    }
    const std::uint64_t gray = index ^ (index >> 1U);
    for (std::size_t j = 0; j < out.size(); ++j) {
      std::uint32_t x = 0;
      for (std::uint64_t bits = gray; bits != 0; bits &= bits - 1) {
        x ^= directions_[(j * kBits) +
                         static_cast<std::size_t>(std::countr_zero(bits))];
      }
      if constexpr (std::same_as<T, float>) {
        out[j] = static_cast<float>(x >> 8U) * 0x1p-24F;
      } else {
        out[j] = static_cast<double>(x) * 0x1p-32;
      }
    }
    return Status::Ok();
  }

  /**
   * @brief The number of dimensions.
   * @return @f$d@f$.
   */
  [[nodiscard]] index_t dimensions() const { return dimensions_; }

 private:
  static constexpr std::uint32_t kBits = 32;

  SobolSequence(index_t dimensions, std::vector<std::uint32_t> directions)
      : dimensions_(dimensions), directions_(std::move(directions)) {}

  index_t dimensions_;
  std::vector<std::uint32_t> directions_;
};

/**
 * @brief The Halton sequence (see the file).
 * @ingroup imce_foundation
 */
class HaltonSequence {
 public:
  /**
   * @brief The sequence of `dimensions` dimensions.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] dimensions @f$d@f$.
   * @return The sequence, or ErrorCode::kInvalidArgument unless
   *   @f$1 \le d \le@f$ kHaltonMaxDimension.
   */
  template <class Self = HaltonSequence>
  [[nodiscard]] static Result<Self> Make(index_t dimensions) {
    if (dimensions < 1 || dimensions > kHaltonMaxDimension) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Halton sequence has 1 to 1024 dimensions");
    }
    return HaltonSequence(internal_random_sequences::Primes(dimensions));
  }

  /**
   * @brief Point `index`.
   * @tparam T A RandomReal.
   * @param[in] index The index, below @f$2^{32}@f$.
   * @param[out] out The @f$d@f$ coordinates.
   * @return OK; ErrorCode::kShape when `out` does not hold @f$d@f$ values;
   *   ErrorCode::kIndex when the index is not below @f$2^{32}@f$.
   */
  template <RandomReal T>
  [[nodiscard]] Status Point(std::uint64_t index, std::span<T> out) const {
    if (out.size() != bases_.size()) {
      return Status(ErrorCode::kShape,
                    "the output must hold one value per dimension");
    }
    if (index >= internal_random_sequences::kIndexLimit) {
      return Status(ErrorCode::kIndex, "a Halton index is below 2^32");
    }
    for (std::size_t j = 0; j < out.size(); ++j) {
      out[j] = internal_random_sequences::RadicalInverse<T>(index, bases_[j]);
    }
    return Status::Ok();
  }

  /**
   * @brief The bases, the first @f$d@f$ primes.
   * @return The bases.
   */
  [[nodiscard]] std::span<const std::uint64_t> bases() const { return bases_; }

 private:
  explicit HaltonSequence(std::vector<std::uint64_t> bases)
      : bases_(std::move(bases)) {}
  std::vector<std::uint64_t> bases_;
};

/**
 * @brief The Hammersley set (see the file).
 * @ingroup imce_foundation
 */
class HammersleySet {
 public:
  /**
   * @brief The set of `points` points in `dimensions` dimensions.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] points @f$n@f$.
   * @param[in] dimensions @f$d@f$.
   * @return The set, or ErrorCode::kInvalidArgument unless
   *   @f$1 \le n \le 2^{32}@f$ and @f$1 \le d \le@f$
   *   kHaltonMaxDimension + 1.
   */
  template <class Self = HammersleySet>
  [[nodiscard]] static Result<Self> Make(std::uint64_t points,
                                         index_t dimensions) {
    if (points < 1 || points > internal_random_sequences::kIndexLimit ||
        dimensions < 1 || dimensions > kHaltonMaxDimension + 1) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Hammersley set has 1 to 2^32 points and 1 to 1025 "
                    "dimensions");
    }
    return HammersleySet(points,
                         internal_random_sequences::Primes(dimensions - 1));
  }

  /**
   * @brief Point `index`.
   * @tparam T A RandomReal.
   * @param[in] index The index, below @f$n@f$.
   * @param[out] out The @f$d@f$ coordinates.
   * @return OK; ErrorCode::kShape when `out` does not hold @f$d@f$ values;
   *   ErrorCode::kIndex when the index is not below @f$n@f$.
   */
  template <RandomReal T>
  [[nodiscard]] Status Point(std::uint64_t index, std::span<T> out) const {
    if (out.size() != bases_.size() + 1) {
      return Status(ErrorCode::kShape,
                    "the output must hold one value per dimension");
    }
    if (index >= points_) {
      return Status(ErrorCode::kIndex,
                    "a Hammersley index is below the number of points");
    }
    out[0] = internal_random_sequences::Quotient<T>(index, points_);
    for (std::size_t j = 0; j < bases_.size(); ++j) {
      out[j + 1] =
          internal_random_sequences::RadicalInverse<T>(index, bases_[j]);
    }
    return Status::Ok();
  }

  /**
   * @brief The number of points.
   * @return @f$n@f$.
   */
  [[nodiscard]] std::uint64_t points() const { return points_; }

 private:
  HammersleySet(std::uint64_t points, std::vector<std::uint64_t> bases)
      : points_(points), bases_(std::move(bases)) {}
  std::uint64_t points_;
  std::vector<std::uint64_t> bases_;
};

namespace internal_random_sequences {

/**
 * @brief @f$(k + u)/n@f$ moved into @f$[k/n, (k + 1)/n)@f$ (exact sign
 *   tests with fused multiply-add).
 * @param[in] k The stratum.
 * @param[in] u A uniform of @f$[0, 1)@f$.
 * @param[in] n The number of strata, at most @f$2^{24}@f$.
 * @return The coordinate.
 * @ingroup imce_foundation
 */
template <RandomReal T>
T Stratified(index_t k, T u, index_t n) {
  const auto low = static_cast<T>(k);
  const auto high = static_cast<T>(k + 1);
  const auto strata = static_cast<T>(n);
  T x = (low + u) / strata;
  while (std::fma(x, strata, -high) >= 0) {
    x = std::nextafter(x, T{0});
  }
  while (std::fma(x, strata, -low) < 0) {
    x = std::nextafter(x, T{1});
  }
  return x;
}

}  // namespace internal_random_sequences

/**
 * @brief A Latin hypercube sample of `points` points in `dimensions`
 *   dimensions (see the file), row by row: coordinate @f$j@f$ of point
 *   @f$i@f$ in `out[i * d + j]`.
 * @tparam T A RandomReal.
 * @tparam G A RandomEngine.
 * @param[in,out] g The engine.
 * @param[in] points @f$n@f$.
 * @param[in] dimensions @f$d@f$.
 * @param[out] out The @f$n d@f$ coordinates.
 * @return OK; ErrorCode::kInvalidArgument unless @f$1 \le n \le@f$
 *   kLatinHypercubeMaxPoints and @f$d \ge 1@f$; ErrorCode::kShape when
 *   `out` does not hold @f$n d@f$ values. Nothing is drawn or written on a
 *   refusal.
 * @ingroup imce_foundation
 */
template <RandomReal T, RandomEngine G>
[[nodiscard]] Status LatinHypercube(G& g, index_t points, index_t dimensions,
                                    std::span<T> out) {
  if (points < 1 || points > kLatinHypercubeMaxPoints || dimensions < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Latin hypercube has 1 to 2^24 points and at least one "
                  "dimension");
  }
  const auto n = static_cast<std::size_t>(points);
  const auto d = static_cast<std::size_t>(dimensions);
  if (out.size() / n != d || out.size() % n != 0) {
    return Status(ErrorCode::kShape,
                  "the output must hold points x dimensions values");
  }
  std::vector<index_t> permutation(n);
  for (std::size_t j = 0; j < d; ++j) {
    std::iota(permutation.begin(), permutation.end(), index_t{0});
    for (std::size_t i = n - 1; i > 0; --i) {
      const UniformIntDistribution pick =
          *UniformIntDistribution::Make(0, static_cast<std::int64_t>(i));
      std::swap(permutation[i],
                permutation[static_cast<std::size_t>(pick.Sample(g))]);
    }
    for (std::size_t i = 0; i < n; ++i) {
      out[(i * d) + j] = internal_random_sequences::Stratified(
          permutation[i], UniformUnit<T>(g), points);
    }
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_RANDOM_SEQUENCES_H_
