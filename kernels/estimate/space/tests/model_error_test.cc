// SPDX-License-Identifier: Apache-2.0
// BoundPeriodicModelError(), DecideTarget() and DecideCoarseTarget()
// (CTX-K-ESTIMATE-SPACE A2). The bounds are checked against the documented
// formulas evaluated in long double here, and against the true model
// errors of periodic coefficients computed by independent period-split
// Gauss-Legendre quadrature in this test: for -(a u')' = 1 on [0, 1] with
// zero end values, q_eps = C - x with C = int y/a / int 1/a,
// u_eps(x) = int_0^x (C - y)/a, and the coarse model u_0 = x (1 - x) /
// (2 a*), q_0 = 1/2 - x (so Q = 1/2, F = 1). For each coefficient the
// sampled maximum errors (solution and gradient at 64 points per period,
// a lower bound of the true maximum), the mean error and the flux error
// must not exceed the bounds. The decisions are checked for every
// combination of available and missing evidence, and every refusal leaves
// the outputs unchanged.
#include "imce/kernels/estimate/model_error.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "estimate_space_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/spatial_work.h"

namespace imce {
namespace {

using estimate_space_test::ExpectRoundedUp;
using estimate_space_test::ExpectSameWork;
using estimate_space_test::SeededWork;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = std::numbers::pi;
// I_0(1), the modified Bessel function (Abramowitz and Stegun 9.8.1;
// sum_k 1 / (4^k k!^2)): the mean of exp(-cos) over a period.
constexpr double kBesselI0At1 = 1.2660658777520083356;
// Agreement of the period-split quadrature with a closed-form flux
// constant: 20-point Gauss-Legendre on 8 sub-intervals per smooth piece is
// exact to rounding for these integrands (about 1e-16 measured).
constexpr double kQuadratureTolerance = 1e-13;

PeriodicModelHypotheses BLike(double period, bool whole) {
  PeriodicModelHypotheses h;
  h.lower = 0.0;
  h.upper = 1.0;
  h.period = period;
  h.whole_periods = whole;
  h.coefficient_min = 1.0;
  h.coefficient_max = 3.0;
  h.effective = std::numbers::sqrt3;
  h.inverse_mean_error = 1e-15;
  h.source_max = 1.0;
  h.flux_max = 0.5;
  return h;
}

// Evidence that no refusal can produce, for checking that a refusal
// leaves it unchanged.
ModelErrorAssessment Seeded() {
  return ModelErrorAssessment::Available(1.0, 2.0, 3.0, 4.0);
}

// The bounds of model_error.h in long double: solution, mean, gradient,
// flux.
std::vector<long double> Formula(const PeriodicModelHypotheses& h) {
  const long double length = static_cast<long double>(h.upper) - h.lower;
  const long double eps = h.period;
  const long double inv_eff = 1.0L / h.effective;
  const long double d = std::max((1.0L / h.coefficient_min) - inv_eff,
                                 inv_eff - (1.0L / h.coefficient_max));
  const long double q = h.flux_max;
  const long double w =
      (h.source_max * eps * d / 2.0L) + (q * h.inverse_mean_error);
  const long double sup_i = (2.0L * eps * d * q) + (length * w);
  const long double end_i = h.whole_periods ? length * w : sup_i;
  long double r_low = 1.0L / h.coefficient_max;
  long double r_high = 1.0L / h.coefficient_min;
  if (h.whole_periods) {
    r_low = std::max(r_low, inv_eff - h.inverse_mean_error);
    r_high = std::min(r_high, inv_eff + h.inverse_mean_error);
  }
  const long double gamma = end_i / (length * r_low);
  const long double solution = sup_i + (gamma * length * r_high);
  return {solution, solution, (q * d) + (gamma / h.coefficient_min), gamma};
}

struct Bounded {
  Status status;
  ModelErrorAssessment assessment;
  SpatialEstimateWork work;
};

Bounded Bound(const PeriodicModelHypotheses& h) {
  Bounded out;
  out.status = BoundPeriodicModelError(h, out.assessment, out.work);
  return out;
}

std::vector<double> Bounds(const ModelErrorAssessment& assessment) {
  std::vector<double> out;
  for (const ModelQuantity quantity :
       {ModelQuantity::kSolution, ModelQuantity::kMean,
        ModelQuantity::kGradient, ModelQuantity::kFlux}) {
    out.push_back(assessment.bound(quantity).value_or(kNan));
  }
  return out;
}

TEST(BoundPeriodicModelError, EvaluatesTheDocumentedBound) {
  for (const double period : {0.25, 1.0 / 16.0, 1.0 / 64.0, 0.3}) {
    for (const bool whole : {true, false}) {
      const PeriodicModelHypotheses h = BLike(period, whole);
      const Bounded out = Bound(h);
      ASSERT_TRUE(out.status.ok()) << out.status.message();
      ASSERT_TRUE(out.assessment.available());
      const std::vector<double> bounds = Bounds(out.assessment);
      const std::vector<long double> expected = Formula(h);
      for (std::size_t i = 0; i < 4; ++i) {
        ExpectRoundedUp(bounds[i], expected[i]);
      }
      EXPECT_EQ(out.work.model_error_bounds, 1U);
    }
  }
  // B at eps = 1/4, a whole number of periods, by hand: D = 1 - 1/sqrt 3,
  // w = D / 8, J = D / 4 + D / 8, gamma = (D / 8) sqrt 3.
  const std::vector<double> bounds =
      Bounds(Bound(BLike(0.25, true)).assessment);
  const double d = 1.0 - std::numbers::inv_sqrt3;
  EXPECT_NEAR(bounds[3], d / 8.0 * std::numbers::sqrt3, 1e-14);
  EXPECT_NEAR(bounds[0], (3.0 * d / 8.0) + (d / 8.0), 1e-14);
  EXPECT_NEAR(bounds[2], (d / 2.0) + (d / 8.0 * std::numbers::sqrt3), 1e-14);
}

// One coefficient family: a(x), its period, bounds and harmonic mean, and
// the points inside a period where a may jump.
struct Medium {
  std::string name;
  std::function<double(double)> a;
  double period;
  double a_min;
  double a_max;
  double effective;
  double inverse_mean_error;
  std::vector<double> jumps;  // fractions of the period
  // The flux constant C in closed form for a whole number of periods on
  // [0, 1] (NaN otherwise): 1/2 + eps/12 for 2 + sin (benchmarks.md,
  // section B), 1/2 for exp(cos) (a(eps - t) = a(t)), and 1/2 - 3 eps/20
  // for the laminate (per period int t/a = 7 eps^2/32, int 1/a = 5 eps/8).
  double flux_constant = std::numeric_limits<double>::quiet_NaN();
};

// Composite 20-point Gauss-Legendre over [from, to], split into `pieces`.
long double Integrate(const std::function<long double(double)>& f, double from,
                      double to, int pieces) {
  // Nodes and weights of the 20-point rule on [-1, 1] (Abramowitz and
  // Stegun 25.4.30), the positive half.
  static constexpr double kNodes[] = {0.0765265211334973, 0.2277858511416451,
                                      0.3737060887154195, 0.5108670019508271,
                                      0.6360536807265150, 0.7463319064601508,
                                      0.8391169718222188, 0.9122344282513259,
                                      0.9639719272779138, 0.9931285991850949};
  static constexpr double kWeights[] = {0.1527533871307258, 0.1491729864726037,
                                        0.1420961093183820, 0.1316886384491766,
                                        0.1181945319615184, 0.1019301198172404,
                                        0.0832767415767048, 0.0626720483341091,
                                        0.0406014298003869, 0.0176140071391521};
  long double sum = 0.0L;
  const double width = (to - from) / pieces;
  for (int p = 0; p < pieces; ++p) {
    const double middle = from + ((p + 0.5) * width);
    const double half = 0.5 * width;
    for (int j = 0; j < 10; ++j) {
      sum += kWeights[j] * half *
             (f(middle - (half * kNodes[j])) + f(middle + (half * kNodes[j])));
    }
  }
  return sum;
}

// The integral of f over [from, to], split at every period boundary and
// every jump of `medium` inside it (each smooth piece with 8
// sub-intervals): period-split quadrature.
long double IntegrateMedium(const Medium& medium,
                            const std::function<long double(double)>& f,
                            double from, double to) {
  std::vector<double> cuts{from, to};
  const double first = std::floor(from / medium.period);
  for (double k = first; k * medium.period < to; k += 1.0) {
    cuts.push_back(k * medium.period);
    for (const double fraction : medium.jumps) {
      cuts.push_back((k + fraction) * medium.period);
    }
  }
  std::erase_if(cuts, [from, to](double x) { return x < from || x > to; });
  std::sort(cuts.begin(), cuts.end());
  long double sum = 0.0L;
  for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
    if (cuts[i + 1] > cuts[i]) {
      sum += Integrate(f, cuts[i], cuts[i + 1], 8);
    }
  }
  return sum;
}

struct TrueModelErrors {
  long double flux_constant = 0.0L;
  long double solution = 0.0L;
  long double mean = 0.0L;
  long double gradient = 0.0L;
  long double flux = 0.0L;
};

TrueModelErrors ComputeTrueModelErrors(const Medium& m) {
  const auto inverse = [&m](double y) { return 1.0L / m.a(y); };
  const long double resistance = IntegrateMedium(m, inverse, 0.0, 1.0);
  const long double c =
      IntegrateMedium(
          m, [&](double y) { return y / static_cast<long double>(m.a(y)); },
          0.0, 1.0) /
      resistance;
  TrueModelErrors errors;
  errors.flux_constant = c;
  errors.flux = std::fabs(c - 0.5L);
  const long double mean_eps = IntegrateMedium(
      m, [&](double y) { return (1.0L - y) * (c - y) / m.a(y); }, 0.0, 1.0);
  const long double mean_0 = 1.0L / (12.0L * m.effective);
  errors.mean = std::fabs(mean_eps - mean_0);
  const int samples = static_cast<int>(std::ceil(64.0 / m.period));
  long double u_eps = 0.0L;
  double previous = 0.0;
  for (int j = 1; j <= samples; ++j) {
    const double x = static_cast<double>(j) / samples;
    u_eps += IntegrateMedium(
        m, [&](double y) { return (c - y) / m.a(y); }, previous, x);
    previous = x;
    const long double u_0 = x * (1.0L - x) / (2.0L * m.effective);
    errors.solution = std::max(errors.solution, std::fabs(u_eps - u_0));
    // Inside a piece (not at a jump): the gradient (C - x) / a(x).
    const double inner = x - (0.5 / samples);
    const long double gradient_eps = (c - inner) / m.a(inner);
    const long double gradient_0 = (0.5L - inner) / m.effective;
    errors.gradient =
        std::max(errors.gradient, std::fabs(gradient_eps - gradient_0));
  }
  return errors;
}

std::vector<Medium> Media() {
  std::vector<Medium> media;
  for (const double eps :
       {0.25, 1.0 / 16.0, 1.0 / 64.0, 1.0 / 3.0, 0.3, 0.07}) {
    Medium m{"2+sin eps=" + std::to_string(eps),
             [eps](double x) { return 2.0 + std::sin(2.0 * kPi * x / eps); },
             eps,
             1.0,
             3.0,
             std::numbers::sqrt3,
             1e-15,
             {}};
    if (eps != 0.3 && eps != 0.07) {
      m.flux_constant = 0.5 + (eps / 12.0);
    }
    media.push_back(m);
  }
  for (const double eps : {0.125, 0.11}) {
    Medium m{
        "exp(cos) eps=" + std::to_string(eps),
        [eps](double x) { return std::exp(std::cos(2.0 * kPi * x / eps)); },
        eps,
        1.0 / std::numbers::e,
        std::numbers::e,
        1.0 / kBesselI0At1,
        1e-15,
        {}};
    if (eps == 0.125) {
      m.flux_constant = 0.5;
    }
    media.push_back(m);
  }
  for (const double eps : {0.1, 0.15}) {
    Medium m{"laminate eps=" + std::to_string(eps),
             [eps](double x) {
               const double phase = (x / eps) - std::floor(x / eps);
               return phase < 0.5 ? 1.0 : 4.0;
             },
             eps,
             1.0,
             4.0,
             1.6,
             1e-15,
             {0.5}};
    if (eps == 0.1) {
      m.flux_constant = 0.5 - (3.0 * eps / 20.0);
    }
    media.push_back(m);
  }
  return media;
}

// Whether [0, 1] is a whole number of periods (to rounding).
bool WholePeriods(double period) {
  const double count = 1.0 / period;
  return std::fabs(count - std::round(count)) < 1e-12;
}

TEST(BoundPeriodicModelError, BoundsTheTrueModelErrors) {
  int media = 0;
  for (const Medium& m : Media()) {
    PeriodicModelHypotheses h;
    h.lower = 0.0;
    h.upper = 1.0;
    h.period = m.period;
    h.whole_periods = WholePeriods(m.period);
    h.coefficient_min = m.a_min;
    h.coefficient_max = m.a_max;
    h.effective = m.effective;
    h.inverse_mean_error = m.inverse_mean_error;
    h.source_max = 1.0;
    h.flux_max = 0.5;
    const Bounded out = Bound(h);
    ASSERT_TRUE(out.status.ok()) << m.name;
    const std::vector<double> bounds = Bounds(out.assessment);
    const TrueModelErrors errors = ComputeTrueModelErrors(m);
    // The quadrature reproduces the closed-form flux constant where one is
    // known (a whole number of periods).
    EXPECT_EQ(std::isnan(m.flux_constant), !h.whole_periods) << m.name;
    if (!std::isnan(m.flux_constant)) {
      EXPECT_NEAR(static_cast<double>(errors.flux_constant), m.flux_constant,
                  kQuadratureTolerance)
          << m.name;
    }
    EXPECT_GE(bounds[0], errors.solution) << m.name;
    EXPECT_GE(bounds[1], errors.mean) << m.name;
    EXPECT_GE(bounds[2], errors.gradient) << m.name;
    EXPECT_GE(bounds[3], errors.flux) << m.name;
    // The errors are not negligible: the check is not vacuous.
    EXPECT_GT(errors.gradient, 0.05L) << m.name;
    std::printf(
        "%s whole=%d bound/error solution %.3g mean %.3g gradient "
        "%.3g flux %.3g\n",
        m.name.c_str(), h.whole_periods ? 1 : 0,
        bounds[0] / static_cast<double>(errors.solution),
        bounds[1] / static_cast<double>(errors.mean),
        bounds[2] / static_cast<double>(errors.gradient),
        bounds[3] / static_cast<double>(errors.flux));
    ++media;
  }
  EXPECT_EQ(media, 10);
}

TEST(BoundPeriodicModelError, RefusesInconsistentHypothesesUnchanged) {
  std::vector<PeriodicModelHypotheses> invalid;
  const auto with = [&invalid](auto change) {
    PeriodicModelHypotheses h = BLike(0.25, true);
    change(h);
    invalid.push_back(h);
  };
  for (const double bad : {kNan, kInf, -kInf}) {
    with([bad](PeriodicModelHypotheses& h) { h.lower = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.upper = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.period = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.coefficient_min = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.coefficient_max = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.effective = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.inverse_mean_error = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.source_max = bad; });
    with([bad](PeriodicModelHypotheses& h) { h.flux_max = bad; });
  }
  with([](PeriodicModelHypotheses& h) { h.upper = h.lower; });
  with([](PeriodicModelHypotheses& h) { h.upper = -1.0; });
  with([](PeriodicModelHypotheses& h) {
    h.lower = -1e308;
    h.upper = 1e308;  // the length overflows
  });
  with([](PeriodicModelHypotheses& h) { h.period = 0.0; });
  with([](PeriodicModelHypotheses& h) { h.period = -0.25; });
  with([](PeriodicModelHypotheses& h) { h.coefficient_min = 0.0; });
  with([](PeriodicModelHypotheses& h) { h.coefficient_min = -1.0; });
  with([](PeriodicModelHypotheses& h) { h.coefficient_max = 0.5; });
  with([](PeriodicModelHypotheses& h) { h.effective = 0.5; });
  with([](PeriodicModelHypotheses& h) { h.effective = 3.5; });
  with([](PeriodicModelHypotheses& h) { h.inverse_mean_error = -1e-16; });
  with([](PeriodicModelHypotheses& h) { h.source_max = -1.0; });
  with([](PeriodicModelHypotheses& h) { h.flux_max = -1.0; });
  for (const PeriodicModelHypotheses& h : invalid) {
    ModelErrorAssessment assessment = Seeded();
    SpatialEstimateWork work = SeededWork();
    EXPECT_EQ(BoundPeriodicModelError(h, assessment, work).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(Bounds(assessment), Bounds(Seeded()));
    ExpectSameWork(work, SeededWork());
  }
  EXPECT_EQ(invalid.size(), 40U);
}

// a_min = 1e-300 gives D = 1e300 - 1, and Q D with Q = 1e10 overflows:
// kNumerical. L = eps = 2^-600 with a = 2^500 everywhere makes L r_- =
// 2^-1100 underflow to zero: kNumerical, not a negative bound. A full
// count gives kOverflow. Each leaves the evidence and the work unchanged.
TEST(BoundPeriodicModelError, RefusesAnInfiniteBoundOrAFullCount) {
  PeriodicModelHypotheses h = BLike(0.25, true);
  h.coefficient_min = 1e-300;
  h.effective = 1.0;
  h.flux_max = 1e10;
  PeriodicModelHypotheses tiny;
  tiny.lower = 0.0;
  tiny.upper = 0x1p-600;
  tiny.period = 0x1p-600;
  tiny.whole_periods = true;
  tiny.coefficient_min = 0x1p500;
  tiny.coefficient_max = 0x1p500;
  tiny.effective = 0x1p500;
  for (const PeriodicModelHypotheses& numerical : {h, tiny}) {
    ModelErrorAssessment assessment = Seeded();
    SpatialEstimateWork work = SeededWork();
    EXPECT_EQ(BoundPeriodicModelError(numerical, assessment, work).code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(Bounds(assessment), Bounds(Seeded()));
    ExpectSameWork(work, SeededWork());
  }
  ModelErrorAssessment assessment = Seeded();
  SpatialEstimateWork work = SeededWork();
  work.model_error_bounds = std::numeric_limits<std::uint64_t>::max();
  const SpatialEstimateWork before = work;
  EXPECT_EQ(BoundPeriodicModelError(BLike(0.25, true), assessment, work).code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(Bounds(assessment), Bounds(Seeded()));
  ExpectSameWork(work, before);
}

TEST(ModelErrorAssessment, DefaultCarriesNoEvidence) {
  const ModelErrorAssessment none;
  EXPECT_FALSE(none.available());
  EXPECT_FALSE(none.bound(ModelQuantity::kMean).has_value());
  const ModelErrorAssessment some =
      ModelErrorAssessment::Available(1.0, 2.0, 3.0, 4.0);
  EXPECT_EQ(some.bound(ModelQuantity::kSolution), 1.0);
  EXPECT_EQ(some.bound(ModelQuantity::kMean), 2.0);
  EXPECT_EQ(some.bound(ModelQuantity::kGradient), 3.0);
  EXPECT_EQ(some.bound(ModelQuantity::kFlux), 4.0);
  // A value outside the enumeration, as a corrupted input would carry.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_FALSE(some.bound(static_cast<ModelQuantity>(4)).has_value());
}

SpatialAssessment Estimated(double estimate) {
  return SpatialAssessment::Available(64, 2.0, estimate, estimate, 0.0,
                                      estimate);
}

TEST(DecideTarget, MeetsOnlyWithAnAvailableEstimate) {
  EXPECT_EQ(*DecideTarget(Estimated(0.5), 0.5), TargetDecision::kMet);
  EXPECT_EQ(*DecideTarget(Estimated(0.5), std::nextafter(0.5, 0.0)),
            TargetDecision::kExceeded);
  EXPECT_EQ(*DecideTarget(SpatialAssessment(), 1.0),
            TargetDecision::kUnavailable);
  EXPECT_EQ(*DecideTarget(SpatialAssessment::Unavailable(
                              SpatialUnavailableReason::kNotAsymptotic, 64),
                          1.0),
            TargetDecision::kUnavailable);
  for (const double bad : {0.0, -1.0, kNan, kInf}) {
    EXPECT_EQ(DecideTarget(Estimated(0.5), bad).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

// Distinct bounds 0.5, 1, 2 and 4 per quantity with the estimate 0.25:
// each sum (0.75, 1.25, 2.25, 4.25) is exact and then rounded upward, so
// the sum itself is exceeded and the next double above it is met, and the
// tolerance just above another quantity's sum decides by that quantity's
// own bound.
TEST(DecideCoarseTarget, NeedsModelErrorEvidence) {
  const ModelErrorAssessment model =
      ModelErrorAssessment::Available(0.5, 1.0, 2.0, 4.0);
  const ModelQuantity quantities[] = {
      ModelQuantity::kSolution, ModelQuantity::kMean, ModelQuantity::kGradient,
      ModelQuantity::kFlux};
  const double sums[] = {0.75, 1.25, 2.25, 4.25};
  for (std::size_t i = 0; i < 4; ++i) {
    const ModelQuantity quantity = quantities[i];
    EXPECT_EQ(*DecideCoarseTarget(model, quantity, Estimated(0.25),
                                  std::nextafter(sums[i], 8.0)),
              TargetDecision::kMet);
    EXPECT_EQ(*DecideCoarseTarget(model, quantity, Estimated(0.25), sums[i]),
              TargetDecision::kExceeded);
    for (std::size_t j = 0; j < 4; ++j) {
      EXPECT_EQ(*DecideCoarseTarget(model, quantity, Estimated(0.25),
                                    std::nextafter(sums[j], 8.0)),
                j >= i ? TargetDecision::kMet : TargetDecision::kExceeded)
          << i << " " << j;
    }
    // Without model-error evidence: never met, even with a zero estimate
    // and a large tolerance.
    EXPECT_EQ(*DecideCoarseTarget(ModelErrorAssessment(), quantity,
                                  Estimated(0.0), 1e300),
              TargetDecision::kUnavailable);
    // Without a discretisation estimate.
    EXPECT_EQ(*DecideCoarseTarget(model, quantity, SpatialAssessment(), 1e300),
              TargetDecision::kUnavailable);
  }
  for (const double bad : {0.0, -1.0, kNan, kInf}) {
    EXPECT_EQ(
        DecideCoarseTarget(model, ModelQuantity::kMean, Estimated(0.0), bad)
            .status()
            .code(),
        ErrorCode::kInvalidArgument);
  }
}

}  // namespace
}  // namespace imce
