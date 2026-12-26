// SPDX-License-Identifier: Apache-2.0
// solvers.evolution: the problem of benchmark C and the host path of
// SolveReactionDiffusion() (CTX-S-EVOLUTION, A1 and A2).
//
// - The coefficient is the one of benchmark B (A2): the declaration
//   parity-evolution.json states the coefficient string of ref-B.json and
//   ref-C.json, and ReactionDiffusionCoefficient() reproduces, by
//   quadrature over [0, 1], the integrals of 1/a and x/a and their quotient
//   that ref-B's expected.json tabulates for each period, independently of
//   IMCE.
// - The source and the initial value are those of C: ReactionDiffusionSource()
//   and 2 ReactionDiffusionProfile() reproduce the frozen f and u(0, x) of
//   ref-C's expected.json.
// - The host path converges to the frozen u(delta, x) of C at the design
//   orders (2 in space, 1 or 2 in time), and counts its work.
// - Every refusal of the checks, with the solution and the work unchanged,
//   and the device path where there is no device.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "evolution_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/time/imex.h"
#include "imce/solvers/evolution/reaction_diffusion.h"

namespace imce::evolution_test {
namespace {

// The integral over [0, 1] of f by a 16-point Gauss-Legendre rule on each
// of `pieces` equal subintervals.
template <class F>
double Integral(const F& f, int pieces) {
  const Result<QuadratureRule> rule = MakeGaussLegendreRule(16);
  EXPECT_TRUE(rule.ok());
  double sum = 0.0;
  for (int i = 0; i < pieces; ++i) {
    const double from = static_cast<double>(i) / pieces;
    const double to = static_cast<double>(i + 1) / pieces;
    const double half = 0.5 * (to - from);
    double piece = 0.0;
    for (int k = 0; k < rule->points(); ++k) {
      piece += rule->weight(k) * f(from + half + (half * rule->node(k)));
    }
    sum += half * piece;
  }
  return sum;
}

TEST(EvolutionProblem, DeclaresTheCoefficientOfB) {
  const Json declared = ReadJson("research/interfaces/parity-evolution.json");
  const Json ref_b = ReadJson("research/interfaces/ref-B.json");
  const Json ref_c = ReadJson("research/interfaces/ref-C.json");
  const std::string coefficient = Text(Member(declared, "coefficient"));
  EXPECT_EQ(coefficient, "a(x) = 2 + sin(2 pi x / epsilon)");
  EXPECT_EQ(coefficient, Text(Member(ref_b, "coefficient")));
  EXPECT_EQ(coefficient, Text(Member(ref_c, "coefficient")));
  EXPECT_EQ(Text(Member(declared, "context")), "CTX-S-EVOLUTION");
}

TEST(EvolutionProblem, CoefficientReproducesTheIntegralsOfB) {
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  ASSERT_EQ(periods.size(), 3U);
  for (std::size_t p = 0; p < periods.size(); ++p) {
    const Json& period = Element(periods, p);
    const std::string text = Text(Member(period, "epsilon"));
    const double epsilon = Rational(text);
    // 16 pieces per period, 16 points each: the quadrature error is far
    // below the rounding of the sums.
    const int pieces = static_cast<int>(16.0 / epsilon);
    const double inverse_mean = Integral(
        [epsilon](double x) {
          return 1.0 / ReactionDiffusionCoefficient(epsilon, x);
        },
        pieces);
    const double first_moment = Integral(
        [epsilon](double x) {
          return x / ReactionDiffusionCoefficient(epsilon, x);
        },
        pieces);
    EXPECT_NEAR(inverse_mean, Number(Member(period, "inverse_mean")), 1e-14)
        << text;
    EXPECT_NEAR(first_moment, Number(Member(period, "first_moment")), 1e-14)
        << text;
    EXPECT_NEAR(first_moment / inverse_mean,
                Number(Member(period, "flux_constant")), 1e-14)
        << text;
  }
}

TEST(EvolutionProblem, SourceAndInitialValueReproduceTheFrozenValuesOfC) {
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  const Json& allowance = Member(expected, "reference_error_allowance");
  const double u_allowance = Number(Member(allowance, "u"));
  const double f_allowance = Number(Member(allowance, "f"));
  const Json& xs = Member(expected, "x");
  const Json& cases = Member(expected, "cases");
  ASSERT_EQ(cases.size(), 4U);
  std::int64_t compared = 0;
  for (std::size_t c = 0; c < cases.size(); ++c) {
    const Json& one = Element(cases, c);
    const double epsilon = Rational(Text(Member(one, "epsilon")));
    const double delta = Rational(Text(Member(one, "delta")));
    const Json& times = Member(one, "t");
    ASSERT_EQ(Text(Element(times, 0)), "0");
    for (std::size_t k = 0; k < times.size(); ++k) {
      const double t = Rational(Text(Element(times, k)));
      const Json& f_row = Element(Member(one, "f"), k);
      for (std::size_t j = 0; j < xs.size(); ++j) {
        const double x = Rational(Text(Element(xs, j)));
        const double f = Number(Element(f_row, j));
        // The allowance of the reference, and the rounding of a double
        // evaluation of a source of magnitude up to about 2e3.
        EXPECT_NEAR(ReactionDiffusionSource(epsilon, delta, t, x), f,
                    f_allowance + (1e-14 * std::fmax(1.0, std::fabs(f))))
            << "eps " << epsilon << " delta " << delta << " t " << t
            << " x " << x;
        if (k == 0) {
          const double u0 = Number(Element(Element(Member(one, "u"), 0), j));
          EXPECT_NEAR(2.0 * ReactionDiffusionProfile(epsilon, x), u0,
                      u_allowance + 1e-15)
              << "x " << x;
        }
        ++compared;
      }
    }
  }
  EXPECT_EQ(compared, 4 * 10 * 129);
}

TEST(EvolutionHost, ConvergesToTheFrozenSolutionAtTheDesignOrders) {
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  for (const std::string epsilon : {"1/4", "1/16"}) {
    for (const std::string delta : {"1/10", "1/100"}) {
      const std::vector<double> frozen =
          FrozenSolution(expected, epsilon, delta, delta);
      for (const ImexMethod method :
           {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
        // Halving h quarters the spatial error (order 2); the steps grow
        // by 4 (order 1) or 2 (order 2) so that the temporal error is
        // quartered too: each level divides the error by about 4.
        double previous = std::numeric_limits<double>::quiet_NaN();
        for (int level = 0; level < 4; ++level) {
          EvolutionRequest request;
          request.epsilon = Rational(epsilon);
          request.delta = Rational(delta);
          request.method = method;
          request.final_time = request.delta;
          request.cells = std::int64_t{128} << level;
          request.steps = method == ImexMethod::kImexEuler
                              ? std::int64_t{4} << (2 * level)
                              : std::int64_t{4} << level;
          std::vector<double> u(static_cast<std::size_t>(request.cells - 1));
          EvolutionWork work;
          ASSERT_TRUE(SolveReactionDiffusion(request, ViewOf(u), work).ok());
          const double error = ObservedError(u, request.cells, frozen);
          if (level > 0) {
            const double ratio = previous / error;
            EXPECT_GE(ratio, 3.5) << epsilon << " " << delta << " level "
                                  << level << " error " << error;
            EXPECT_LE(ratio, 4.5) << epsilon << " " << delta << " level "
                                  << level << " error " << error;
          }
          previous = error;
        }
        EXPECT_LT(previous, 1e-3) << epsilon << " " << delta;
      }
    }
  }
}

TEST(EvolutionHost, CountsItsWorkAndCopiesNothing) {
  for (const ImexMethod method :
       {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
    EvolutionRequest request;
    request.method = method;
    request.cells = 64;
    request.steps = 5;
    std::vector<double> u(63);
    EvolutionWork work = SeededWork();
    const EvolutionWork before = work;
    ASSERT_TRUE(SolveReactionDiffusion(request, ViewOf(u), work).ok());
    const std::int64_t stages = method == ImexMethod::kImexEuler ? 1 : 2;
    // Gauss-Legendre with the default 4 points: 4 per cell for the
    // coefficient, 8 per interior node for each of the two averages, and
    // one initial value per interior node.
    EXPECT_EQ(work.space.coefficient_evaluations,
              before.space.coefficient_evaluations + (4 * 64));
    EXPECT_EQ(work.space.source_evaluations,
              before.space.source_evaluations + (2 * 8 * 63) + 63);
    EXPECT_EQ(work.space.cells_assembled, before.space.cells_assembled + 64);
    EXPECT_EQ(work.time.steps, before.time.steps + 5);
    EXPECT_EQ(work.time.failed_steps, before.time.failed_steps);
    EXPECT_EQ(work.time.stage_solves, before.time.stage_solves + (5 * stages));
    EXPECT_EQ(work.time.stage_unknowns,
              before.time.stage_unknowns + (5 * stages * 63));
    EXPECT_EQ(work.time.source_evaluations,
              before.time.source_evaluations + (5 * stages));
    EXPECT_EQ(work.time.operator_applications,
              before.time.operator_applications + (5 * (stages - 1)));
    EXPECT_EQ(work.device_launches, before.device_launches);
    EXPECT_EQ(work.host_to_device_copies, before.host_to_device_copies);
    EXPECT_EQ(work.device_to_host_copies, before.device_to_host_copies);
    EXPECT_EQ(work.host_to_device_bytes, before.host_to_device_bytes);
    EXPECT_EQ(work.device_to_host_bytes, before.device_to_host_bytes);
  }
}

// A refused request: the status, the solution and the work unchanged.
void ExpectRefused(const EvolutionRequest& request, ErrorCode code,
                   const std::string& what) {
  std::vector<double> u(
      request.cells >= 2 && request.cells <= 4096
          ? static_cast<std::size_t>(request.cells - 1)
          : std::size_t{3},
      -7.25);
  const std::vector<double> before_u = u;
  EvolutionWork work = SeededWork();
  const EvolutionWork before = work;
  const Status status = SolveReactionDiffusion(request, ViewOf(u), work);
  EXPECT_EQ(status.code(), code) << what << ": " << status.message();
  EXPECT_EQ(u, before_u) << what;
  ExpectSameWork(work, before);
}

TEST(EvolutionRefusal, Epsilon) {
  for (const double epsilon :
       {0.0, -0.25, std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), 0x1p-501, 0.3, 2.0,
        1.0 / 3.0 + 1e-9, 0x1p-21}) {
    EvolutionRequest request;
    request.cells = 4;
    request.epsilon = epsilon;
    ExpectRefused(request, ErrorCode::kInvalidArgument,
                  "epsilon " + std::to_string(epsilon));
  }
}

TEST(EvolutionRefusal, Delta) {
  for (const double delta :
       {0.0, -0.1, std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), 0x1p-501, 0x1p501}) {
    EvolutionRequest request;
    request.cells = 4;
    request.delta = delta;
    ExpectRefused(request, ErrorCode::kInvalidArgument,
                  "delta " + std::to_string(delta));
  }
}

TEST(EvolutionRefusal, FinalTime) {
  for (const double time :
       {0.0, -0.1, std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), 0x1p-501, 0x1p501}) {
    EvolutionRequest request;
    request.cells = 4;
    request.final_time = time;
    ExpectRefused(request, ErrorCode::kInvalidArgument,
                  "time " + std::to_string(time));
  }
}

TEST(EvolutionRefusal, Method) {
  EvolutionRequest request;
  request.cells = 4;
  request.method = static_cast<ImexMethod>(7);
  ExpectRefused(request, ErrorCode::kInvalidArgument, "method");
}

TEST(EvolutionRefusal, Cells) {
  for (const std::int64_t cells :
       {std::int64_t{-1}, std::int64_t{0}, std::int64_t{1},
        kMaxEvolutionCells + 1}) {
    EvolutionRequest request;
    request.cells = cells;
    ExpectRefused(request, ErrorCode::kInvalidArgument,
                  "cells " + std::to_string(cells));
  }
}

TEST(EvolutionRefusal, Steps) {
  for (const std::int64_t steps :
       {std::int64_t{-1}, std::int64_t{0}, kMaxEvolutionSteps + 1}) {
    EvolutionRequest request;
    request.cells = 4;
    request.steps = steps;
    ExpectRefused(request, ErrorCode::kInvalidArgument,
                  "steps " + std::to_string(steps));
  }
}

TEST(EvolutionRefusal, Space) {
  EvolutionRequest request;
  request.cells = 4;
  request.space = static_cast<MemorySpace>(5);
  ExpectRefused(request, ErrorCode::kInvalidArgument, "space");
}

TEST(EvolutionRefusal, SolutionSize) {
  for (const std::size_t size : {std::size_t{0}, std::size_t{2},
                                 std::size_t{4}}) {
    EvolutionRequest request;
    request.cells = 4;
    std::vector<double> u(size, -7.25);
    const std::vector<double> before_u = u;
    EvolutionWork work = SeededWork();
    const EvolutionWork before = work;
    EXPECT_EQ(SolveReactionDiffusion(request, ViewOf(u), work).code(),
              ErrorCode::kShape)
        << size;
    EXPECT_EQ(u, before_u);
    ExpectSameWork(work, before);
  }
}

TEST(EvolutionRefusal, SolutionMemory) {
  EvolutionRequest request;
  request.cells = 4;
  std::vector<double> u(3, -7.25);
  EvolutionWork work = SeededWork();
  const EvolutionWork before = work;
  EXPECT_EQ(SolveReactionDiffusion(request, ViewOf(u, MemorySpace::kDevice),
                                   work)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(u, std::vector<double>(3, -7.25));
  ExpectSameWork(work, before);
}

TEST(EvolutionRefusal, BoundariesAreAccepted) {
  struct Boundary {
    double epsilon;
    double delta;
    double time;
    std::int64_t cells;
    std::int64_t steps;
  };
  for (const Boundary& b : {Boundary{1.0, 0.1, 0.1, 2, 1},
                            Boundary{0x1p-20, 0.1, 0.1, 2, 1},
                            Boundary{0.25, 0x1p-500, 0x1p-500, 3, 1},
                            Boundary{0.25, 0x1p500, 0x1p-500, 3, 2},
                            Boundary{0.25, 0.1, 0x1p-500, 3, 1}}) {
    EvolutionRequest request;
    request.epsilon = b.epsilon;
    request.delta = b.delta;
    request.final_time = b.time;
    request.cells = b.cells;
    request.steps = b.steps;
    std::vector<double> u(static_cast<std::size_t>(b.cells - 1),
                          std::numeric_limits<double>::quiet_NaN());
    EvolutionWork work;
    EXPECT_TRUE(SolveReactionDiffusion(request, ViewOf(u), work).ok())
        << b.epsilon << " " << b.delta << " " << b.time;
    for (const double value : u) {
      EXPECT_TRUE(std::isfinite(value));
    }
  }
}

TEST(EvolutionRefusal, LargestCellsAreAccepted) {
  // The largest number of cells, with one step.
  EvolutionRequest request;
  request.cells = kMaxEvolutionCells;
  request.steps = 1;
  std::vector<double> u(static_cast<std::size_t>(kMaxEvolutionCells - 1));
  EvolutionWork work;
  EXPECT_TRUE(SolveReactionDiffusion(request, ViewOf(u), work).ok());
}

TEST(EvolutionDevice, WithoutTheDeviceIsUnavailable) {
  EvolutionRequest request;
  request.cells = 4;
  request.space = MemorySpace::kDevice;
  std::vector<double> u(3, -7.25);
  EvolutionWork work = SeededWork();
  const EvolutionWork before = work;
  const Status status = SolveReactionDiffusion(request, ViewOf(u), work);
  if (kRequireDevice) {
    // The CUDA build: the device path runs (parity_test checks its values).
    EXPECT_TRUE(status.ok()) << status.message();
    EXPECT_EQ(work.host_to_device_copies, before.host_to_device_copies + 5);
    EXPECT_EQ(work.device_to_host_copies, before.device_to_host_copies + 1);
  } else {
    EXPECT_EQ(status.code(), ErrorCode::kUnavailable) << status.message();
    EXPECT_EQ(u, std::vector<double>(3, -7.25));
    ExpectSameWork(work, before);
  }
}

}  // namespace
}  // namespace imce::evolution_test
