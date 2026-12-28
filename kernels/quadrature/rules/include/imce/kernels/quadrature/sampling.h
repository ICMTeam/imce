// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Monte Carlo and randomised quasi-Monte Carlo integration over a
 *   box, with standard-error estimates.
 *
 * Both integrate @f$f@f$ over the box
 * @f$B = \prod_i [l_i, u_i]@f$ of dimension @f$d@f$ (1 to
 * kMaxSamplingDimension) and volume @f$V = \prod_i (u_i - l_i)@f$, mapping a
 * point @f$y \in [0, 1)^d@f$ to @f$x_i = l_i + (u_i - l_i) y_i@f$.
 *
 * Monte Carlo: @f$N@f$ independent uniform points from the counter-based
 * engine Philox4x32 of foundation.random seeded with `seed` (coordinates
 * drawn in order by UniformUnit<double>); estimate
 * @f$V \bar f@f$ and standard error @f$V s / \sqrt N@f$, @f$s^2@f$ the
 * sample variance (Welford's update). The error is
 * @f$O(N^{-1/2})@f$ in probability; the standard error estimates its
 * standard deviation.
 *
 * Randomised quasi-Monte Carlo: @f$R@f$ replicates of the first @f$N@f$
 * points @f$p_k@f$ (index 0 to @f$N - 1@f$) of the Sobol or Halton sequence
 * of foundation.random, each shifted modulo 1 by its own uniform vector
 * @f$\Delta_r@f$ from Philox4x32 seeded with `seed` (Cranley and
 * Patterson, SIAM J. Numer. Anal. 13, 1976):
 * @f$y = p_k + \Delta_r - \lfloor p_k + \Delta_r \rfloor@f$. Each
 * replicate mean @f$m_r@f$ is an unbiased estimate; the estimate is
 * @f$V \bar m@f$ and the standard error
 * @f$V \sqrt{\sum_r (m_r - \bar m)^2 / (R (R - 1))}@f$. For integrands of
 * bounded variation the error of each replicate is
 * @f$O(N^{-1} (\log N)^d)@f$ (Koksma–Hlawka), much smaller than Monte Carlo
 * at the same number of points for smooth integrands of low dimension.
 *
 * Checks first (a refused call changes and charges nothing): bounds of
 * different lengths are kShape; a dimension outside 1 to
 * kMaxSamplingDimension, a bound not finite or outside the numeric domain
 * (zero or of magnitude in @f$[2^{-500}, 2^{500}]@f$), @f$u_i \le l_i@f$, a
 * volume that is not finite or is zero, or counts outside their ranges are
 * kInvalidArgument. Otherwise one integral is charged and one evaluation
 * per call of @f$f@f$; a value that is not finite ends the integration with
 * kNumerical (charged as a failed integral, result unchanged). The
 * integrand is called on the calling thread as `f(x)` with a
 * `std::span<const double>` of @f$d@f$ coordinates, valid during the call.
 * The functions are `noexcept`: an integrand that throws ends the program.
 * Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_SAMPLING_H_
#define IMCE_KERNELS_QUADRATURE_SAMPLING_H_

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/random/distributions.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/random/sequences.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {

/// The largest dimension of a sampled integral.
/// @ingroup imce_kernels
inline constexpr int kMaxSamplingDimension = 64;

/// The largest total number of integrand calls of a sampled integral
/// (@f$2^{40}@f$).
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxSamples = std::int64_t{1} << 40;

/// The largest number of replicates of a quasi-Monte Carlo integral.
/// @ingroup imce_kernels
inline constexpr int kMaxReplicates = 1024;

/**
 * @brief An integrand of several variables: an lvalue `f` callable as
 *   `f(x)` for a `std::span<const double>` `x`, with a result convertible
 *   to `double`.
 * @ingroup imce_kernels
 */
template <class F>
concept PointIntegrand = requires(F& f, std::span<const double> x) {
  { f(x) } -> std::convertible_to<double>;
};

/**
 * @brief The low-discrepancy sequence of a quasi-Monte Carlo integral.
 * @ingroup imce_kernels
 */
enum class LowDiscrepancySequence : unsigned char {
  kSobol,   ///< SobolSequence (Joe–Kuo directions).
  kHalton,  ///< HaltonSequence (prime bases).
};

/**
 * @brief The outcome of a sampled integral.
 * @ingroup imce_kernels
 */
struct SamplingResult {
  double estimate = 0.0;        ///< The estimate of the integral.
  double standard_error = 0.0;  ///< Its estimated standard deviation.
  std::int64_t samples = 0;     ///< The integrand calls made.
};

namespace internal_kernels_quadrature_sampling {

/**
 * @brief Checks a box and returns its widths and volume.
 * @param[in] lower The lower bounds.
 * @param[in] upper The upper bounds.
 * @param[out] widths The widths @f$u_i - l_i@f$.
 * @param[out] volume The volume.
 * @return OK, kShape or kInvalidArgument (see the file).
 */
[[nodiscard]] inline Status CheckBox(std::span<const double> lower,
                                     std::span<const double> upper,
                                     std::vector<double>& widths,
                                     double& volume) noexcept {
  if (lower.size() != upper.size()) {
    return Status(ErrorCode::kShape, "the bounds have different lengths");
  }
  if (lower.empty() ||
      lower.size() > static_cast<std::size_t>(kMaxSamplingDimension)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a sampled integral has 1 to 64 dimensions");
  }
  const auto in_domain = [](double x) {
    const double m = std::fabs(x);
    return m == 0.0 || (m >= 0x1p-500 && m <= 0x1p500);
  };
  widths.assign(lower.size(), 0.0);
  volume = 1.0;
  for (std::size_t i = 0; i < lower.size(); ++i) {
    if (!in_domain(lower[i]) || !in_domain(upper[i]) ||
        !(lower[i] < upper[i])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a bound is outside the numeric domain or not below its "
                    "upper bound");
    }
    widths[i] = upper[i] - lower[i];
    volume *= widths[i];
  }
  if (!std::isfinite(volume) || volume == 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the volume of the box is not a finite nonzero number");
  }
  return Status::Ok();
}

/// The coordinate of a unit-cube value in the box, kept in the box.
/// @param[in] lower The lower bound.
/// @param[in] width The width.
/// @param[in] upper The upper bound.
/// @param[in] y The value in @f$[0, 1)@f$.
/// @return The coordinate.
[[nodiscard]] inline double Map(double lower, double width, double upper,
                                double y) noexcept {
  return std::fmin(lower + (width * y), upper);
}

}  // namespace internal_kernels_quadrature_sampling

/**
 * @brief Monte Carlo integral of `f` over the box [`lower`, `upper`] with
 *   `samples` points (see the file).
 * @param[in] f The integrand.
 * @param[in] lower The lower bounds @f$l_i@f$.
 * @param[in] upper The upper bounds @f$u_i > l_i@f$.
 * @param[in] samples @f$N@f$, 2 to kMaxSamples.
 * @param[in] seed The seed of Philox4x32.
 * @param[out] result The estimate, standard error and @f$N@f$; changed only
 *   on success.
 * @param[in,out] work The counts.
 * @return OK, kShape, kInvalidArgument or kNumerical (see the file).
 * @ingroup imce_kernels
 */
template <PointIntegrand F>
[[nodiscard]] Status IntegrateMonteCarlo(F&& f, std::span<const double> lower,
                                         std::span<const double> upper,
                                         std::int64_t samples,
                                         std::uint64_t seed,
                                         SamplingResult& result,
                                         QuadratureWork& work) noexcept {
  namespace internal = internal_kernels_quadrature_sampling;
  std::vector<double> widths;
  double volume = 0.0;
  if (Status s = internal::CheckBox(lower, upper, widths, volume); !s.ok()) {
    return s;
  }
  if (samples < 2 || samples > kMaxSamples) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Monte Carlo integral has 2 to 2^40 samples");
  }
  ++work.integrals;
  Philox4x32 engine(seed);
  std::vector<double> x(lower.size());
  double mean = 0.0;
  double m2 = 0.0;
  for (std::int64_t k = 0; k < samples; ++k) {
    for (std::size_t i = 0; i < x.size(); ++i) {
      x[i] = internal::Map(lower[i], widths[i], upper[i],
                           UniformUnit<double>(engine));
    }
    ++work.integrand_evaluations;
    std::span<const double> coordinates(x);  // An lvalue (the concept).
    const double value = f(coordinates);
    if (!std::isfinite(value)) {
      ++work.failed_integrals;
      return Status(ErrorCode::kNumerical, "the integrand is not finite");
    }
    const double delta = value - mean;
    mean += delta / static_cast<double>(k + 1);
    m2 += delta * (value - mean);
  }
  const auto n = static_cast<double>(samples);
  result = {volume * mean, volume * std::sqrt(m2 / (n - 1.0) / n), samples};
  return Status::Ok();
}

/**
 * @brief Randomised quasi-Monte Carlo integral of `f` over the box
 *   [`lower`, `upper`] (see the file).
 * @param[in] f The integrand.
 * @param[in] lower The lower bounds @f$l_i@f$.
 * @param[in] upper The upper bounds @f$u_i > l_i@f$.
 * @param[in] points @f$N@f$ points per replicate, 1 to @f$2^{32}@f$.
 * @param[in] replicates @f$R@f$, 2 to kMaxReplicates, with
 *   @f$N R \le@f$ kMaxSamples.
 * @param[in] sequence The sequence.
 * @param[in] seed The seed of the shifts.
 * @param[out] result The estimate, standard error and @f$N R@f$; changed
 *   only on success.
 * @param[in,out] work The counts.
 * @return OK, kShape, kInvalidArgument or kNumerical (see the file).
 * @ingroup imce_kernels
 */
template <PointIntegrand F>
[[nodiscard]] Status IntegrateQuasiMonteCarlo(
    F&& f, std::span<const double> lower, std::span<const double> upper,
    std::int64_t points, int replicates, LowDiscrepancySequence sequence,
    std::uint64_t seed, SamplingResult& result, QuadratureWork& work) noexcept {
  namespace internal = internal_kernels_quadrature_sampling;
  std::vector<double> widths;
  double volume = 0.0;
  if (Status s = internal::CheckBox(lower, upper, widths, volume); !s.ok()) {
    return s;
  }
  if (points < 1 || points > (std::int64_t{1} << 32) || replicates < 2 ||
      replicates > kMaxReplicates || points > kMaxSamples / replicates) {
    return Status(ErrorCode::kInvalidArgument,
                  "a quasi-Monte Carlo integral has 1 to 2^32 points, 2 to "
                  "1024 replicates and at most 2^40 samples");
  }
  const auto d = static_cast<index_t>(lower.size());
  Result<SobolSequence> sobol = SobolSequence::Make(d);
  Result<HaltonSequence> halton = HaltonSequence::Make(d);
  if (!sobol.ok() || !halton.ok()) {
    return Status(ErrorCode::kInternal, "a sequence could not be made");
  }
  ++work.integrals;
  Philox4x32 engine(seed);
  std::vector<double> shift(lower.size());
  std::vector<double> p(lower.size());
  std::vector<double> x(lower.size());
  std::vector<double> means(static_cast<std::size_t>(replicates));
  for (double& m : means) {
    for (double& s : shift) {
      s = UniformUnit<double>(engine);
    }
    double sum = 0.0;
    for (std::int64_t k = 0; k < points; ++k) {
      const auto index = static_cast<std::uint64_t>(k);
      const Status point = sequence == LowDiscrepancySequence::kSobol
                               ? sobol->Point<double>(index, p)
                               : halton->Point<double>(index, p);
      if (!point.ok()) {
        return Status(ErrorCode::kInternal, "a sequence point failed");
      }
      for (std::size_t i = 0; i < x.size(); ++i) {
        double y = p[i] + shift[i];
        if (y >= 1.0) {
          y -= 1.0;
        }
        x[i] = internal::Map(lower[i], widths[i], upper[i], y);
      }
      ++work.integrand_evaluations;
      std::span<const double> coordinates(x);  // An lvalue (the concept).
      const double value = f(coordinates);
      if (!std::isfinite(value)) {
        ++work.failed_integrals;
        return Status(ErrorCode::kNumerical, "the integrand is not finite");
      }
      sum += value;
    }
    m = sum / static_cast<double>(points);
  }
  double mean = 0.0;
  for (const double m : means) {
    mean += m;
  }
  mean /= replicates;
  double squares = 0.0;
  for (const double m : means) {
    squares += (m - mean) * (m - mean);
  }
  const auto r = static_cast<double>(replicates);
  result = {volume * mean, volume * std::sqrt(squares / (r * (r - 1.0))),
            points * replicates};
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_SAMPLING_H_
