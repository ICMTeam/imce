// SPDX-License-Identifier: Apache-2.0
// SolveBracketed: bisection, Illinois and Brent on roots known in closed
// form or published (sqrt 2, the real root of Wallis's cubic x^3 - 2x - 5,
// the Dottie number), each criterion (interval at full precision, absolute
// and relative width, residual, an exact zero at an end), the bracket kept
// at every end of a solve, fewer evaluations for Illinois and Brent than
// for bisection on these smooth problems, every failure by name with root
// untouched, the work counted, and results at the scales 2^-400 and 2^400
// equal to those scales times the result at scale 1, bit for bit.
#include "imce/kernels/algebra/bracketing.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

#include "imce/foundation/core/status.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::SameBits;

// The real root of x^3 - 2x - 5 (Wallis), to more digits than a double.
constexpr double kWallis = 2.09455148154232659148238654057930296385730610562;
// The fixed point of cos (OEIS A003957).
constexpr double kDottie = 0.73908513321516064165531208767387340401341175890;

constexpr BracketMethod kMethods[] = {
    BracketMethod::kBisection, BracketMethod::kIllinois, BracketMethod::kBrent};

struct Case {
  double (*f)(double);
  double a;
  double b;
  double root;
};

double SquareMinusTwo(double x) { return (x * x) - 2.0; }
double WallisCubic(double x) { return (x * x * x) - (2.0 * x) - 5.0; }
double CosMinusX(double x) { return std::cos(x) - x; }

constexpr Case kCases[] = {
    {SquareMinusTwo, 1.0, 2.0, std::numbers::sqrt2},
    {WallisCubic, 2.0, 3.0, kWallis},
    {CosMinusX, 0.0, 1.0, kDottie},
};

struct Solved {
  Status status;
  double root = std::numeric_limits<double>::quiet_NaN();
  BracketReport report;
  AlgebraWork work;
};

Solved Solve(double (*f)(double), double a, double b,
             const BracketOptions& options) {
  Solved s;
  s.status = SolveBracketed(
      [f](double x, double& value) {
        value = f(x);
        return Status::Ok();
      },
      a, b, options, s.root, s.report, s.work);
  return s;
}

TEST(SolveBracketed, EveryMethodReachesFullPrecisionWithZeroTolerances) {
  // With the tolerances 0 a solve ends when the bracket is at most
  // 2^-51 |x| wide or holds no double inside: the root lies within that
  // width of the best end, up to the rounding of f near the root (below
  // another 2^-51 |x| for these functions).
  for (const Case& c : kCases) {
    std::int64_t evaluations[3] = {0, 0, 0};
    for (const BracketMethod method : kMethods) {
      BracketOptions options;
      options.method = method;
      const Solved s = Solve(c.f, c.a, c.b, options);
      ASSERT_TRUE(s.status.ok()) << s.status.message();
      EXPECT_TRUE(s.report.outcome == BracketOutcome::kConvergedInterval ||
                  s.report.outcome == BracketOutcome::kConvergedResidual);
      EXPECT_LE(std::fabs(s.root - c.root), 0x1p-50 * c.root)
          << static_cast<int>(method);
      // The final bracket holds a sign change, and the root returned is
      // one of its ends.
      EXPECT_LE(c.f(s.report.lower) * c.f(s.report.upper), 0.0);
      EXPECT_LE(s.report.lower, s.report.upper);
      EXPECT_TRUE(s.root == s.report.lower || s.root == s.report.upper);
      EXPECT_EQ(s.report.best, s.root);
      // The best end: the smaller |f| of the two, evaluated here (either
      // end on a tie).
      EXPECT_LE(std::fabs(c.f(s.root)),
                std::min(std::fabs(c.f(s.report.lower)),
                         std::fabs(c.f(s.report.upper))));
      // It holds the reference root, up to the rounding of f near the root
      // (the computed sign of f is right outside 2^-51 |root| of it for
      // these functions).
      EXPECT_LE(s.report.lower - (0x1p-51 * c.root), c.root);
      EXPECT_LE(c.root, s.report.upper + (0x1p-51 * c.root));
      // The termination condition of the outcome, with the tolerances 0.
      if (s.report.outcome == BracketOutcome::kConvergedInterval) {
        const double width = s.report.upper - s.report.lower;
        const bool narrow = width <= 0x1p-51 * std::fabs(s.root);
        const bool no_double_inside =
            std::nextafter(s.report.lower, s.report.upper) >= s.report.upper;
        EXPECT_TRUE(narrow || no_double_inside) << width;
      } else {
        EXPECT_EQ(s.report.residual, 0.0);
      }
      EXPECT_EQ(s.report.residual, c.f(s.root));
      // Two evaluations at the ends and one per iteration, all charged.
      EXPECT_EQ(s.report.evaluations, s.report.iterations + 2);
      EXPECT_EQ(s.work.residual_evaluations, s.report.evaluations);
      EXPECT_EQ(s.work.nonlinear_solves, 1);
      EXPECT_EQ(s.work.failed_nonlinear_solves, 0);
      evaluations[static_cast<int>(method)] = s.report.evaluations;
    }
    EXPECT_LT(evaluations[1], evaluations[0]);
    EXPECT_LT(evaluations[2], evaluations[0]);
  }
}

TEST(SolveBracketed, TheWidthToleranceBoundsTheFinalBracket) {
  for (const Case& c : kCases) {
    for (const BracketMethod method : kMethods) {
      for (const bool relative : {false, true}) {
        BracketOptions options;
        options.method = method;
        if (relative) {
          options.relative_tolerance = 1e-10;
        } else {
          options.absolute_tolerance = 1e-6;
        }
        const Solved s = Solve(c.f, c.a, c.b, options);
        ASSERT_TRUE(s.status.ok());
        if (s.report.outcome == BracketOutcome::kConvergedInterval) {
          const double width = s.report.upper - s.report.lower;
          const double allowed = relative ? 1e-10 * std::fabs(s.root) : 1e-6;
          EXPECT_LE(width, allowed);
          EXPECT_LE(std::fabs(s.root - c.root), allowed);
        } else {
          EXPECT_EQ(s.report.outcome, BracketOutcome::kConvergedResidual);
          EXPECT_EQ(c.f(s.root), 0.0);
        }
      }
    }
  }
}

TEST(SolveBracketed, TheResidualToleranceStopsAtASmallValue) {
  for (const BracketMethod method : kMethods) {
    BracketOptions options;
    options.method = method;
    options.residual_tolerance = 1e-3;
    const Solved s = Solve(WallisCubic, 2.0, 3.0, options);
    ASSERT_TRUE(s.status.ok());
    EXPECT_EQ(s.report.outcome, BracketOutcome::kConvergedResidual);
    EXPECT_LE(std::fabs(WallisCubic(s.root)), 1e-3);
    // f' >= 10 on [2, 3]: the root is within 1e-4 of it.
    EXPECT_LE(std::fabs(s.root - kWallis), 1e-4);
  }
}

TEST(SolveBracketed, AnExactZeroAtAnEndIsTheRoot) {
  for (const BracketMethod method : kMethods) {
    BracketOptions options;
    options.method = method;
    const Solved low = Solve([](double x) { return x; }, 0.0, 1.0, options);
    ASSERT_TRUE(low.status.ok());
    EXPECT_EQ(low.report.outcome, BracketOutcome::kConvergedResidual);
    EXPECT_EQ(low.root, 0.0);
    EXPECT_EQ(low.report.iterations, 0);
    EXPECT_EQ(low.report.evaluations, 2);
    const Solved high =
        Solve([](double x) { return x - 1.0; }, -1.0, 1.0, options);
    ASSERT_TRUE(high.status.ok());
    EXPECT_EQ(high.root, 1.0);
    // An exact zero inside: f(x) = x on [-1, 3], whose bisection midpoint
    // 1, then 0 (from [-1, 1]), is exact.
    if (method == BracketMethod::kBisection) {
      const Solved inside =
          Solve([](double x) { return x; }, -1.0, 3.0, options);
      ASSERT_TRUE(inside.status.ok());
      EXPECT_EQ(inside.root, 0.0);
      EXPECT_EQ(inside.report.iterations, 2);
      EXPECT_EQ(inside.report.outcome, BracketOutcome::kConvergedResidual);
    }
  }
}

TEST(SolveBracketed, EveryFailureByName) {
  for (const BracketMethod method : kMethods) {
    BracketOptions options;
    options.method = method;
    {
      // Not bracketed: x^2 + 1 on [-1, 1].
      Solved s =
          Solve([](double x) { return (x * x) + 1.0; }, -1.0, 1.0, options);
      EXPECT_EQ(s.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(s.report.outcome, BracketOutcome::kNotBracketed);
      EXPECT_TRUE(std::isnan(s.root));
      EXPECT_EQ(s.report.evaluations, 2);
      EXPECT_EQ(s.work.failed_nonlinear_solves, 1);
    }
    {
      // Not finite at an end.
      const Solved s = Solve(
          [](double x) {
            return x > 0.5 ? std::numeric_limits<double>::infinity() : x;
          },
          -1.0, 1.0, options);
      EXPECT_EQ(s.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(s.report.outcome, BracketOutcome::kNotFinite);
      EXPECT_TRUE(std::isnan(s.root));
    }
    {
      // Not finite inside: f = x - 1/4 at the ends and NaN at the first
      // new point.
      int calls = 0;
      Solved s;
      s.status = SolveBracketed(
          [&](double x, double& value) {
            ++calls;
            value = calls >= 3 ? std::numeric_limits<double>::quiet_NaN()
                               : x - 0.25;
            return Status::Ok();
          },
          -1.0, 1.0, options, s.root, s.report, s.work);
      EXPECT_EQ(s.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(s.report.outcome, BracketOutcome::kNotFinite);
      EXPECT_EQ(calls, 3);
      EXPECT_EQ(s.report.iterations, 1);
      EXPECT_TRUE(std::isnan(s.root));
    }
    {
      // The iteration limit: five points for x^2 - 2 on [1, 2]; the bracket
      // still holds sqrt 2.
      BracketOptions limited = options;
      limited.max_iterations = 5;
      limited.method = method;
      const Solved s = Solve(SquareMinusTwo, 1.0, 2.0, limited);
      if (s.status.ok()) {
        // Only Brent and Illinois could converge in five points; they do
        // not here.
        ADD_FAILURE() << "converged in five points";
      }
      EXPECT_EQ(s.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(s.report.outcome, BracketOutcome::kIterationLimit);
      EXPECT_EQ(s.report.iterations, 5);
      EXPECT_EQ(s.report.evaluations, 7);
      EXPECT_LE(s.report.lower, std::numbers::sqrt2);
      EXPECT_GE(s.report.upper, std::numbers::sqrt2);
      EXPECT_TRUE(std::isnan(s.root));
      if (method == BracketMethod::kBisection) {
        EXPECT_EQ(s.report.upper - s.report.lower, 1.0 / 32.0);
      }
    }
    {
      // A failing function: its Status, root untouched.
      int calls = 0;
      double root = -7.0;
      BracketReport report;
      AlgebraWork work;
      const Status status = SolveBracketed(
          [&](double x, double& value) {
            if (++calls == 4) {
              return Status(ErrorCode::kProvider, "f failed");
            }
            value = SquareMinusTwo(x);
            return Status::Ok();
          },
          1.0, 2.0, options, root, report, work);
      EXPECT_EQ(status.code(), ErrorCode::kProvider);
      EXPECT_EQ(status.message(), "f failed");
      EXPECT_EQ(report.outcome, BracketOutcome::kCallbackFailure);
      EXPECT_EQ(root, -7.0);
      EXPECT_EQ(work.failed_nonlinear_solves, 1);
    }
  }
}

// f_s(x) = (x / s)^2 - 2 on [s, 2 s]: every operation scales by the power
// of two s exactly, so the root at s = 2^-400 and 2^400 is s times that at
// s = 1, bit for bit, with the same counts.
TEST(SolveBracketed, ResultsScaleExactlyWithTheUnknown) {
  // f(x) = (x / s)^2 - 2 on [s, 2 s], and also its values scaled by s: every
  // decision depends on ratios of values and of lengths, so the root is s
  // times the unit one, bit for bit, with the same evaluations.
  for (const BracketMethod method : kMethods) {
    for (const bool scale_values : {false, true}) {
      double unit = 0.0;
      std::int64_t unit_evaluations = 0;
      BracketOutcome unit_outcome = BracketOutcome::kNotRun;
      for (const double s : {1.0, 0x1p-400, 0x1p400}) {
        double root = 0.0;
        BracketReport report;
        AlgebraWork work;
        BracketOptions options;
        options.method = method;
        ASSERT_TRUE(SolveBracketed(
                        [s, scale_values](double x, double& value) {
                          const double y = x / s;
                          value = ((y * y) - 2.0) * (scale_values ? s : 1.0);
                          return Status::Ok();
                        },
                        s, 2.0 * s, options, root, report, work)
                        .ok());
        if (s == 1.0) {
          unit = root;
          unit_evaluations = report.evaluations;
          unit_outcome = report.outcome;
        } else {
          EXPECT_TRUE(SameBits(root / s, unit));
          EXPECT_EQ(report.evaluations, unit_evaluations);
          EXPECT_EQ(report.outcome, unit_outcome);
        }
      }
    }
  }
}

}  // namespace
}  // namespace imce
