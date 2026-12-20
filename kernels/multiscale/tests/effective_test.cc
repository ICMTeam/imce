// SPDX-License-Identifier: Apache-2.0
// Tests of EffectiveCoefficient() in kernels.multiscale (CTX-K-MULTISCALE
// A1). The expected values are closed forms independent of the code under
// test: the harmonic mean sqrt 3 of 2 + sin (the mean of 1 / (2 + sin) is
// 1 / sqrt(2^2 - 1^2)); the exact value of the N-node mean of 1 / (2 + sin),
// from the Fourier series 1 / (2 + cos t) = (1 + 2 sum_k (sqrt 3 - 2)^k
// cos k t) / sqrt 3, of which N equally spaced nodes keep the terms with
// k = m N, so that 1 / a_N = (1 + 2 sum_m (sqrt 3 - 2)^{m N}
// cos(m N pi / 2)) / sqrt 3 (summed here in long double); the rational
// values for N = 1 to 4 (2, 2, 26/15, 12/7) from the node values; the mean
// I_0(1) of exp(-cos) (the modified Bessel function, tabulated in
// Abramowitz and Stegun, table 9.8); a reciprocal that is a trigonometric
// polynomial; a two-phase laminate, whose harmonic mean 2 a b / (a + b)
// differs from its arithmetic mean; and constants. The counts of the work
// are checked call by call against a counting coefficient.
#include "imce/kernels/multiscale/effective.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/work.h"

namespace imce {
namespace {

// The sums have at most 64 terms of magnitude at most 1, and the sine
// arguments are below 30 in magnitude: rounding of the sum, of the
// arguments and of the sines is a few 1e-16 relative; 1e-14 leaves a
// margin. The truncation error of the trapezoidal sum at 32 or more nodes
// is below 3 (2 - sqrt 3)^32 < 2e-18 (see effective.h).
constexpr double kTolerance = 1e-14;
// The rational and series values: at most 40 terms, each rounded once.
constexpr double kExactTolerance = 1e-15;

// The mean I_0(1) of exp(-cos(2 pi y)) over one period; I_0(1) =
// 1.266065877752008335598... (Abramowitz and Stegun, table 9.8, to 10
// digits; the further digits from its series sum_k (1/4)^k / (k!)^2).
constexpr double kBesselI0At1 = 1.2660658777520083356;

UniformMesh Period(double lower, double upper, extent_t cells) {
  Result<UniformMesh> mesh =
      MakeUniformMesh(lower, upper, cells, MeshBoundary::kPeriodic);
  EXPECT_TRUE(mesh.ok()) << mesh.status().message();
  return *mesh;
}

// The effective coefficient, expected to succeed.
double Effective(auto&& coefficient, const UniformMesh& period,
                 MultiscaleWork& work) {
  double effective = -1.0;
  const Status status =
      EffectiveCoefficient(coefficient, period, effective, work);
  EXPECT_TRUE(status.ok()) << status.message();
  return effective;
}

double Effective(auto&& coefficient, const UniformMesh& period) {
  MultiscaleWork work;
  return Effective(coefficient, period, work);
}

void ExpectRelative(double actual, double expected, double tolerance) {
  EXPECT_LE(std::fabs(actual - expected), tolerance * std::fabs(expected))
      << "actual " << actual << " expected " << expected;
}

void ExpectWork(const MultiscaleWork& work, std::int64_t evaluations,
                std::int64_t computations, std::int64_t failures) {
  EXPECT_EQ(work.coefficient_evaluations, evaluations);
  EXPECT_EQ(work.effective_coefficients, computations);
  EXPECT_EQ(work.failed_effective_coefficients, failures);
}

// 1 / a_N for a = 2 + sin(2 pi (y - c) / L) on N equally spaced nodes from
// c, from the Fourier series (see the file comment), in long double.
double ExactNodeEffective(int nodes) {
  const long double sqrt3 = std::numbers::sqrt3_v<long double>;
  const long double ratio = sqrt3 - 2.0L;  // -(2 - sqrt 3)
  const long double step = std::pow(ratio, static_cast<long double>(nodes));
  long double power = 1.0L;
  long double series = 0.0L;
  for (int m = 1; m <= 64; ++m) {
    power *= step;
    // cos(m N pi / 2) by the residue of m N modulo 4.
    constexpr int kCosine[] = {1, 0, -1, 0};
    series += power * kCosine[(m * nodes) % 4];
  }
  const long double inverse_mean = (1.0L + (2.0L * series)) / sqrt3;
  return static_cast<double>(1.0L / inverse_mean);
}

TEST(EffectiveCoefficient, IsTheHarmonicMeanSqrt3Of2PlusSine) {
  struct Case {
    double period;
    double start;
  };
  const std::vector<Case> cases = {
      {1.0, 0.0},   {0.25, 0.0},          {1.0 / 16, 0.0}, {1.0 / 64, 0.0},
      {0.25, 0.75}, {1.0 / 64, 3.0 / 64}, {0.3, 0.0},      {0.3, -0.7},
  };
  for (const Case& c : cases) {
    const double eps = c.period;
    const auto a = [eps](double& y) {
      return 2.0 + std::sin(2.0 * std::numbers::pi * y / eps);
    };
    for (const extent_t nodes : {32, 33, 64}) {
      SCOPED_TRACE(testing::Message() << "period " << eps << " start "
                                      << c.start << " nodes " << nodes);
      ExpectRelative(Effective(a, Period(c.start, c.start + eps, nodes)),
                     std::numbers::sqrt3, kTolerance);
    }
  }
}

TEST(EffectiveCoefficient, EqualsTheExactNodeMeanForFewNodes) {
  const auto a = [](double& y) {
    return 2.0 + std::sin(2.0 * std::numbers::pi * y);
  };
  // The node values 2; 2, 2; 2, 2 + sqrt 3 / 2, 2 - sqrt 3 / 2; 2, 3, 2, 1.
  EXPECT_EQ(Effective(a, Period(0.0, 1.0, 1)), 2.0);
  EXPECT_EQ(Effective(a, Period(0.0, 1.0, 2)), 2.0);
  ExpectRelative(Effective(a, Period(0.0, 1.0, 3)), 26.0 / 15.0,
                 kExactTolerance);
  ExpectRelative(Effective(a, Period(0.0, 1.0, 4)), 12.0 / 7.0,
                 kExactTolerance);
  for (int nodes = 1; nodes <= 40; ++nodes) {
    SCOPED_TRACE(nodes);
    const double expected = ExactNodeEffective(nodes);
    ExpectRelative(Effective(a, Period(0.0, 1.0, nodes)), expected,
                   kExactTolerance);
    // The series is the exact N-node value, so it must also tend to
    // sqrt 3 geometrically: its deviation relative to sqrt 3 is at most
    // 3 (2 - sqrt 3)^N (the bound of effective.h), checked here with an
    // allowance of kExactTolerance for the rounding of the series.
    EXPECT_LE(std::fabs(expected - std::numbers::sqrt3),
              std::numbers::sqrt3 *
                  ((3.0 * std::pow(2.0 - std::numbers::sqrt3, nodes)) +
                   kExactTolerance));
  }
  // Few nodes are visibly wrong: the effective coefficient is computed
  // from the nodes, not assumed.
  EXPECT_GT(std::fabs(ExactNodeEffective(4) - std::numbers::sqrt3), 1e-2);
}

TEST(EffectiveCoefficient, IsTheHarmonicMeanOfOtherCoefficients) {
  // exp(cos): the mean of exp(-cos) is I_0(1).
  const auto exponential = [](double& y) {
    return std::exp(std::cos(2.0 * std::numbers::pi * y));
  };
  ExpectRelative(Effective(exponential, Period(0.0, 1.0, 32)),
                 1.0 / kBesselI0At1, kTolerance);
  ExpectRelative(Effective(exponential, Period(-2.5, -1.5, 64)),
                 1.0 / kBesselI0At1, kTolerance);

  // 1 / a = 1 + cos / 2, a trigonometric polynomial of degree 1: exact
  // from 2 nodes on; 1 node sees only 1 / a(0) = 3/2.
  const auto reciprocal = [](double& y) {
    return 1.0 / (1.0 + (0.5 * std::cos(2.0 * std::numbers::pi * y)));
  };
  ExpectRelative(Effective(reciprocal, Period(0.0, 1.0, 1)), 2.0 / 3.0,
                 kExactTolerance);
  for (const extent_t nodes : {2, 3, 5, 8}) {
    ExpectRelative(Effective(reciprocal, Period(0.0, 1.0, nodes)), 1.0,
                   kExactTolerance);
  }

  // A laminate of 1 on [0, 1/2) and 4 on [1/2, 1): an even number of nodes
  // puts half of them in each phase, so the result is exactly the harmonic
  // mean 2 * 1 * 4 / 5 = 8/5, not the arithmetic mean 5/2.
  const auto laminate = [](double& y) { return y < 0.5 ? 1.0 : 4.0; };
  for (const extent_t nodes : {2, 4, 64}) {
    ExpectRelative(Effective(laminate, Period(0.0, 1.0, nodes)), 1.6,
                   kExactTolerance);
  }

  // Constants, also near the ends of the range of doubles.
  for (const double value : {3.0, 1e-300, 1e300, 1e308}) {
    const auto constant = [value](double&) { return value; };
    for (const extent_t nodes : {1, 7, 64}) {
      ExpectRelative(Effective(constant, Period(0.0, 1.0, nodes)), value,
                     kTolerance);
      ExpectRelative(Effective(constant, Period(-2.0, 5.0, nodes)), value,
                     kTolerance);
    }
  }
}

TEST(EffectiveCoefficient, ChargesOneEvaluationPerNode) {
  const UniformMesh period = Period(0.25, 0.5, 64);
  std::vector<double> points;
  const auto a = [&points](double& y) {
    points.push_back(y);
    return 2.0 + std::sin(8.0 * std::numbers::pi * y);
  };
  MultiscaleWork work;
  ExpectRelative(Effective(a, period, work), std::numbers::sqrt3, kTolerance);
  ExpectWork(work, 64, 1, 0);
  ASSERT_EQ(points.size(), 64U);
  for (index_t i = 0; i < 64; ++i) {
    EXPECT_EQ(points[static_cast<std::size_t>(i)], period.Node(i)) << i;
  }
  // The counts accumulate over calls.
  static_cast<void>(Effective(a, Period(0.0, 1.0, 5), work));
  ExpectWork(work, 69, 2, 0);
  EXPECT_EQ(points.size(), 69U);
}

TEST(EffectiveCoefficient, RefusesABoundedMeshWithoutWork) {
  Result<UniformMesh> bounded = MakeUniformMesh(0.0, 1.0, 8);
  ASSERT_TRUE(bounded.ok());
  int calls = 0;
  const auto a = [&calls](double&) {
    ++calls;
    return 2.0;
  };
  MultiscaleWork work;
  double effective = -1.0;
  const Status status = EffectiveCoefficient(a, *bounded, effective, work);
  EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(effective, -1.0);
  EXPECT_EQ(calls, 0);
  ExpectWork(work, 0, 0, 0);
}

TEST(EffectiveCoefficient, FailsOnACoefficientThatIsNotPositiveAndFinite) {
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  // The third value is bad; the computation stops there, having made and
  // charged three calls. 1e-310 is positive but its reciprocal overflows.
  for (const double bad :
       {0.0, -0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), kInfinity,
        -kInfinity, 1e-310}) {
    SCOPED_TRACE(bad);
    int calls = 0;
    const auto a = [&calls, bad](double&) {
      ++calls;
      return calls == 3 ? bad : 2.0;
    };
    MultiscaleWork work;
    double effective = -1.0;
    const Status status =
        EffectiveCoefficient(a, Period(0.0, 1.0, 8), effective, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(effective, -1.0);
    EXPECT_EQ(calls, 3);
    ExpectWork(work, 3, 1, 1);
  }
}

TEST(EffectiveCoefficient, FailsWhenTheSumOrTheResultOverflows) {
  // 1 / 1e-308 = 1e308: the second reciprocal makes the sum overflow, and
  // the computation stops there, having made and charged two calls.
  {
    int calls = 0;
    const auto a = [&calls](double&) {
      ++calls;
      return 1e-308;
    };
    MultiscaleWork work;
    double effective = -1.0;
    EXPECT_EQ(
        EffectiveCoefficient(a, Period(0.0, 1.0, 4), effective, work).code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(effective, -1.0);
    EXPECT_EQ(calls, 2);
    ExpectWork(work, 2, 1, 1);
  }
  // 1 / DBL_MAX is subnormal and rounds below it, so N / S overflows after
  // all N calls.
  for (const extent_t nodes : {1, 2}) {
    int calls = 0;
    const auto a = [&calls](double&) {
      ++calls;
      return std::numeric_limits<double>::max();
    };
    MultiscaleWork work;
    double effective = -1.0;
    EXPECT_EQ(EffectiveCoefficient(a, Period(0.0, 1.0, nodes), effective, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(effective, -1.0);
    EXPECT_EQ(calls, nodes);
    ExpectWork(work, nodes, 1, 1);
  }
  // A failure is charged on top of earlier work: 3 calls that succeed, then
  // 1 that fails.
  MultiscaleWork work;
  int calls = 0;
  const auto good = [&calls](double&) {
    ++calls;
    return 2.0;
  };
  static_cast<void>(Effective(good, Period(0.0, 1.0, 3), work));
  const auto bad = [&calls](double&) {
    ++calls;
    return -2.0;
  };
  double effective = -1.0;
  EXPECT_EQ(
      EffectiveCoefficient(bad, Period(0.0, 1.0, 3), effective, work).code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(calls, 4);
  ExpectWork(work, 4, 2, 1);
}

}  // namespace
}  // namespace imce
