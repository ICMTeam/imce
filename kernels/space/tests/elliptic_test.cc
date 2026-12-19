// SPDX-License-Identifier: Apache-2.0
// Tests of SolveElliptic() and the recovery functions against exact
// solutions written in the test: a manufactured solution with a
// coefficient whose period does not divide the interval (design order 2
// of the solution, gradient and flux), the effective medium of benchmark B
// (a constant coefficient, exact for the quadratic solution), the
// harmonic structure of the scheme (a source-free problem whose node
// values are exact), conservation, the charged work, and the refusals and
// numerical failures listed in the tests below. No expected value comes
// from IMCE.
#include "imce/kernels/space/elliptic.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/work.h"
#include "space_test_support.h"

namespace imce {
namespace {

using space_test::Mesh;
using space_test::Order;
using space_test::PartOf;
using space_test::Solve;
using space_test::Solved;
using space_test::ViewOf;

constexpr double kPi = std::numbers::pi;

// The observed orders must be within this of the design order 2: the
// pre-asymptotic deviation on these meshes is below 0.01, so a scheme of
// order 1 or 3 fails by far.
constexpr double kOrderTolerance = 0.05;
// Errors of the order test stay above this, far above rounding (1e-13), so
// the observed order is the scheme's.
constexpr double kAboveRounding = 1e-8;
// Conservation: the load quadrature error (four Gauss-Legendre points on
// half cells of width 1/80, about 1e-15) plus the rounding of a difference
// of fluxes of size 10.
constexpr double kConservationTolerance = 1e-12;
// A few units in the last place of values of size below 1 (node values
// u <= 0.08) and of size 1 (fluxes q <= 1/2, interpolated u <= 3).
constexpr double kExactValueTolerance = 1e-15;
constexpr double kExactFluxTolerance = 1e-14;
// The source-free problem: node values of size 3 and fluxes of size 3 from
// conductances integrated by four Gauss-Legendre points per cell of 1/16
// (quadrature error of 1/(1 + x) below 1e-14) and 16 eliminations.
constexpr double kHarmonicValueTolerance = 1e-13;
constexpr double kHarmonicFluxTolerance = 1e-12;

// The manufactured problem: a(x) = 2 + sin(2 pi x / 0.3), whose period
// 0.3 does not divide [0, 1], and u(x) = sin(pi x), so u(0) = u(1) = 0,
// u' = pi cos(pi x), q = a u' and f = -(a u')' = -(a' u' + a u'').
struct Manufactured {
  static constexpr double kWave = 2.0 * kPi / 0.3;
  static double A(double x) { return 2.0 + std::sin(kWave * x); }
  static double DA(double x) { return kWave * std::cos(kWave * x); }
  static double U(double x) { return std::sin(kPi * x); }
  static double DU(double x) { return kPi * std::cos(kPi * x); }
  static double D2U(double x) { return -kPi * kPi * std::sin(kPi * x); }
  static double Q(double x) { return A(x) * DU(x); }
  static double F(double x) { return -((DA(x) * DU(x)) + (A(x) * D2U(x))); }
};

auto ManufacturedA() {
  return [](double& x) { return Manufactured::A(x); };
}
auto ManufacturedF() {
  return [](double& x) { return Manufactured::F(x); };
}

// Maximum errors of the recovered solution, gradient and flux at `points`.
struct Errors {
  double solution = 0.0;
  double gradient = 0.0;
  double flux = 0.0;
};

Errors ManufacturedErrors(extent_t cells, const std::vector<double>& points) {
  Solved s = Solve(cells, ManufacturedA(), ManufacturedF());
  EXPECT_TRUE(s.status.ok()) << s.status.message();
  Errors e;
  for (const double x : points) {
    double u = 0.0;
    double g = 0.0;
    double q = 0.0;
    EXPECT_TRUE(RecoverSolution(s.mesh, ViewOf(s.solution), x, u).ok());
    EXPECT_TRUE(RecoverGradient(s.mesh, ViewOf(s.flux), ManufacturedA(),
                                ManufacturedF(), {}, x, g, s.work)
                    .ok());
    EXPECT_TRUE(
        RecoverFlux(s.mesh, ViewOf(s.flux), ManufacturedF(), {}, x, q, s.work)
            .ok());
    // std::fmax would drop a NaN.
    EXPECT_TRUE(std::isfinite(u) && std::isfinite(g) && std::isfinite(q)) << x;
    e.solution = std::fmax(e.solution, std::fabs(u - Manufactured::U(x)));
    e.gradient = std::fmax(e.gradient, std::fabs(g - Manufactured::DU(x)));
    e.flux = std::fmax(e.flux, std::fabs(q - Manufactured::Q(x)));
  }
  return e;
}

// The observed orders of the solution, gradient and flux on N = 40 2^k
// cells, k = 0..5, at `points`, must be within 0.05 of 2 for every pair
// (N, 2N) with N >= 80.
void ExpectOrderTwo(const std::vector<double>& points) {
  Errors coarse = ManufacturedErrors(40, points);
  for (extent_t cells = 80; cells <= 1280; cells *= 2) {
    const Errors fine = ManufacturedErrors(cells, points);
    const double orders[] = {Order(coarse.solution, fine.solution),
                             Order(coarse.gradient, fine.gradient),
                             Order(coarse.flux, fine.flux)};
    for (const double order : orders) {
      if (cells > 80) {
        EXPECT_NEAR(order, 2.0, kOrderTolerance) << "N = " << cells;
      }
    }
    EXPECT_GT(fine.solution, kAboveRounding)
        << "N = " << cells;  // clear of rounding
    EXPECT_GT(fine.flux, kAboveRounding) << "N = " << cells;
    coarse = fine;
  }
}

TEST(SolveElliptic, ShowsOrderTwoAtTheNodesOnAManufacturedSolution) {
  std::vector<double> nodes;
  nodes.reserve(41);
  for (int j = 0; j <= 40; ++j) {
    nodes.push_back(j / 40.0);
  }
  ExpectOrderTwo(nodes);
}

TEST(SolveElliptic, ShowsOrderTwoInsideTheCellsOnAManufacturedSolution) {
  // (3 j + 1) / 120 is a node of no mesh N = 40 2^k.
  std::vector<double> inside;
  inside.reserve(40);
  for (int j = 0; j < 40; ++j) {
    inside.push_back((3.0 * j + 1.0) / 120.0);
  }
  ExpectOrderTwo(inside);
}

TEST(SolveElliptic, ConservesTheExactLoadOfEveryControlVolume) {
  // q_i - q_{i-1} = -int_{m_{i-1}}^{m_i} f = q(m_i) - q(m_{i-1}), with the
  // exact flux q of the manufactured solution.
  const extent_t cells = 40;
  Solved s = Solve(cells, ManufacturedA(), ManufacturedF());
  ASSERT_TRUE(s.status.ok());
  for (index_t i = 1; i < cells; ++i) {
    const auto at = static_cast<std::size_t>(i);
    const double exact = Manufactured::Q(s.mesh.Centre(i)) -
                         Manufactured::Q(s.mesh.Centre(i - 1));
    EXPECT_NEAR(s.flux[at] - s.flux[at - 1], exact, kConservationTolerance)
        << i;
  }
}

TEST(SolveElliptic, IsExactOnTheEffectiveMediumOfBenchmarkB) {
  // a = sqrt 3, f = 1: u_0 = x (1 - x) / (2 sqrt 3) is quadratic, which the
  // scheme reproduces at the nodes, and q_0 = 1/2 - x at the centres.
  const double sqrt3 = std::numbers::sqrt3;
  for (const extent_t cells : {1, 2, 8, 64}) {
    Solved s = Solve(
        cells, [sqrt3](double&) { return sqrt3; }, [](double&) { return 1.0; });
    ASSERT_TRUE(s.status.ok()) << cells;
    for (index_t i = 0; i <= cells; ++i) {
      const double x = s.mesh.Node(i);
      EXPECT_NEAR(s.solution[static_cast<std::size_t>(i)],
                  x * (1.0 - x) / (2.0 * sqrt3), kExactValueTolerance)
          << cells << " " << i;
    }
    for (index_t i = 0; i < cells; ++i) {
      EXPECT_NEAR(s.flux[static_cast<std::size_t>(i)], 0.5 - s.mesh.Centre(i),
                  kExactFluxTolerance)
          << cells << " " << i;
    }
  }
}

TEST(SolveElliptic, IsExactAtTheNodesWithoutASource) {
  // f = 0, u(0) = 1, u(1) = 3, a = 1 + x: q is constant and
  // u(x) = 1 + 2 ln(1 + x) / ln 2; the harmonic cell conductances make the
  // node values exact up to the quadrature of 1/a.
  Solved s = Solve(
      16, [](double& x) { return 1.0 + x; }, [](double&) { return 0.0; }, 1.0,
      3.0);
  ASSERT_TRUE(s.status.ok());
  EXPECT_EQ(s.solution.front(), 1.0);
  EXPECT_EQ(s.solution.back(), 3.0);
  for (index_t i = 0; i <= 16; ++i) {
    const double x = s.mesh.Node(i);
    EXPECT_NEAR(s.solution[static_cast<std::size_t>(i)],
                1.0 + (2.0 * std::log1p(x) / std::numbers::ln2),
                kHarmonicValueTolerance)
        << i;
  }
  for (const double q : s.flux) {
    EXPECT_NEAR(q, 2.0 / std::numbers::ln2, kHarmonicFluxTolerance);
  }
  // A constant coefficient: u = 1 + 2 x exactly between the nodes too.
  Solved line = Solve(
      5, [](double&) { return 1.0; }, [](double&) { return 0.0; }, 1.0, 3.0);
  ASSERT_TRUE(line.status.ok());
  for (const double x : {0.0, 0.05, 0.3, 0.71, 1.0}) {
    double u = 0.0;
    ASSERT_TRUE(RecoverSolution(line.mesh, ViewOf(line.solution), x, u).ok());
    EXPECT_NEAR(u, 1.0 + (2.0 * x), kExactValueTolerance) << x;
  }
  // The end values are returned exactly, also where the interpolation
  // would cancel: u(0) = 2^54, u(1) = 1 on one cell.
  Solved steep = Solve(
      1, [](double&) { return 1.0; }, [](double&) { return 0.0; }, 0x1p54, 1.0);
  ASSERT_TRUE(steep.status.ok());
  for (const auto& [x, expected] : {std::pair{0.0, 0x1p54}, {1.0, 1.0}}) {
    double u = 0.0;
    ASSERT_TRUE(RecoverSolution(steep.mesh, ViewOf(steep.solution), x, u).ok());
    EXPECT_EQ(u, expected) << x;
  }
}

// The seven counts of a SpaceWork, each stated by the test.
struct Counts {
  std::int64_t coefficient_evaluations;
  std::int64_t source_evaluations;
  std::int64_t cells_assembled;
  std::int64_t linear_solves;
  std::int64_t linear_unknowns;
  std::int64_t elliptic_solves;
  std::int64_t failed_elliptic_solves;
};

// Every count of `work` equals that of `expected`.
void ExpectWork(const SpaceWork& work, const Counts& expected) {
  EXPECT_EQ(work.coefficient_evaluations, expected.coefficient_evaluations);
  EXPECT_EQ(work.source_evaluations, expected.source_evaluations);
  EXPECT_EQ(work.cells_assembled, expected.cells_assembled);
  EXPECT_EQ(work.linear_solves, expected.linear_solves);
  EXPECT_EQ(work.linear_unknowns, expected.linear_unknowns);
  EXPECT_EQ(work.elliptic_solves, expected.elliptic_solves);
  EXPECT_EQ(work.failed_elliptic_solves, expected.failed_elliptic_solves);
}

TEST(SolveElliptic, ChargesItsWork) {
  // N = 10 cells, 4 points: 40 coefficient calls (one rule per cell), 72
  // source calls (two half cells for each of the 9 interior nodes), one
  // linear solve of 9 unknowns.
  int coefficient_calls = 0;
  int source_calls = 0;
  Solved s = Solve(
      10,
      [&coefficient_calls](double&) {
        ++coefficient_calls;
        return 2.0;
      },
      [&source_calls](double&) {
        ++source_calls;
        return 1.0;
      });
  ASSERT_TRUE(s.status.ok());
  EXPECT_EQ(coefficient_calls, 40);
  EXPECT_EQ(source_calls, 72);
  ExpectWork(s.work, {.coefficient_evaluations = 40,
                      .source_evaluations = 72,
                      .cells_assembled = 10,
                      .linear_solves = 1,
                      .linear_unknowns = 9,
                      .elliptic_solves = 1,
                      .failed_elliptic_solves = 0});
  // Recovery: 4 source calls off the centre, none at it, and one
  // coefficient call for the gradient.
  double q = 0.0;
  SpaceWork recovered;
  ASSERT_TRUE(RecoverFlux(
                  s.mesh, ViewOf(s.flux), [](double&) { return 1.0; }, {}, 0.12,
                  q, recovered)
                  .ok());
  EXPECT_EQ(recovered.source_evaluations, 4);
  ASSERT_TRUE(RecoverFlux(
                  s.mesh, ViewOf(s.flux), [](double&) { return 1.0; }, {},
                  s.mesh.Centre(3), q, recovered)
                  .ok());
  EXPECT_EQ(recovered.source_evaluations, 4);
  EXPECT_EQ(q, s.flux[3]);
  ASSERT_TRUE(RecoverGradient(
                  s.mesh, ViewOf(s.flux), [](double&) { return 2.0; },
                  [](double&) { return 1.0; }, {}, 0.12, q, recovered)
                  .ok());
  ExpectWork(recovered, {.coefficient_evaluations = 1,
                         .source_evaluations = 8,
                         .cells_assembled = 0,
                         .linear_solves = 0,
                         .linear_unknowns = 0,
                         .elliptic_solves = 0,
                         .failed_elliptic_solves = 0});
  // One cell: no interior unknown, the flux k_0 (u_1 - u_0) = a (3 - 1).
  Solved one = Solve(
      1, [](double&) { return 2.0; }, [](double&) { return 1.0; }, 1.0, 3.0);
  ASSERT_TRUE(one.status.ok());
  EXPECT_EQ(one.solution, (std::vector<double>{1.0, 3.0}));
  EXPECT_DOUBLE_EQ(one.flux[0], 4.0);
  ExpectWork(one.work, {.coefficient_evaluations = 4,
                        .source_evaluations = 0,
                        .cells_assembled = 1,
                        .linear_solves = 1,
                        .linear_unknowns = 0,
                        .elliptic_solves = 1,
                        .failed_elliptic_solves = 0});
}

// A call refused by its checks: the status, and nothing changed.
void ExpectRefused(const Status& status, ErrorCode code,
                   const std::vector<double>& before,
                   const std::vector<double>& after, const SpaceWork& work) {
  EXPECT_EQ(status.code(), code) << status.message();
  EXPECT_EQ(before, after);
  ExpectWork(work, {.coefficient_evaluations = 0,
                    .source_evaluations = 0,
                    .cells_assembled = 0,
                    .linear_solves = 0,
                    .linear_unknowns = 0,
                    .elliptic_solves = 0,
                    .failed_elliptic_solves = 0});
}

TEST(SolveElliptic, RefusesInvalidArgumentsWithoutChangingAnything) {
  const auto a = [](double&) { return 1.0; };
  const auto f = [](double&) { return 1.0; };
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  const std::vector<double> marked(5, 7.0);
  std::vector<double> u = marked;
  std::vector<double> q(4, 7.0);
  std::vector<double> scratch(5, 7.0);
  SpaceWork work;
  Result<UniformMesh> ring =
      MakeUniformMesh(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  ASSERT_TRUE(ring.ok());
  ExpectRefused(SolveElliptic(*ring, a, f, 0.0, 0.0, {}, ViewOf(u), ViewOf(q),
                              ViewOf(scratch), work),
                ErrorCode::kInvalidArgument, marked, u, work);
  for (const int points : {0, -1, 65}) {
    ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {points}, ViewOf(u),
                                ViewOf(q), ViewOf(scratch), work),
                  ErrorCode::kInvalidArgument, marked, u, work);
  }
  for (const double bad : {std::nan(""), HUGE_VAL}) {
    ExpectRefused(SolveElliptic(mesh, a, f, bad, 0.0, {}, ViewOf(u), ViewOf(q),
                                ViewOf(scratch), work),
                  ErrorCode::kInvalidArgument, marked, u, work);
    ExpectRefused(SolveElliptic(mesh, a, f, 0.0, bad, {}, ViewOf(u), ViewOf(q),
                                ViewOf(scratch), work),
                  ErrorCode::kInvalidArgument, marked, u, work);
  }
  std::vector<double> short_vector(4, 7.0);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, ViewOf(short_vector),
                              ViewOf(q), ViewOf(scratch), work),
                ErrorCode::kShape, std::vector<double>(4, 7.0), short_vector,
                work);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, ViewOf(u),
                              ViewOf(scratch), ViewOf(scratch), work),
                ErrorCode::kShape, marked, u, work);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, ViewOf(u), ViewOf(q),
                              ViewOf(q), work),
                ErrorCode::kShape, marked, u, work);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, ViewOf(u), ViewOf(q),
                              ViewOf(scratch, MemorySpace::kDevice), work),
                ErrorCode::kMemoryAccess, marked, u, work);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, ViewOf(u), ViewOf(q),
                              ViewOf(u), work),
                ErrorCode::kInvalidArgument, marked, u, work);
  // The flux inside the solution: elements 1 to 4 of a vector of 9.
  std::vector<double> shared(9, 7.0);
  ExpectRefused(SolveElliptic(mesh, a, f, 0.0, 0.0, {}, PartOf(shared, 0, 5),
                              PartOf(shared, 1, 4), ViewOf(scratch), work),
                ErrorCode::kInvalidArgument, std::vector<double>(9, 7.0),
                shared, work);
  EXPECT_EQ(q, std::vector<double>(4, 7.0));
  EXPECT_EQ(scratch, std::vector<double>(5, 7.0));
}

TEST(SolveElliptic, ReportsACoefficientOrSourceThatIsNotUsable) {
  const auto f = [](double&) { return 1.0; };
  for (const double bad : {0.0, -1.0, std::nan(""), HUGE_VAL}) {
    // Bad only on the third cell [0.5, 0.75] of four.
    Solved s = Solve(
        4, [bad](double& x) { return x > 0.5 && x < 0.75 ? bad : 1.0; }, f);
    EXPECT_EQ(s.status.code(), ErrorCode::kNumerical) << bad;
    // Cells 0 and 1 and the rule of cell 2: 12 coefficient calls; the
    // right half of cell 0 and both halves of cell 1: 12 source calls.
    ExpectWork(s.work, {.coefficient_evaluations = 12,
                        .source_evaluations = 12,
                        .cells_assembled = 3,
                        .linear_solves = 0,
                        .linear_unknowns = 0,
                        .elliptic_solves = 1,
                        .failed_elliptic_solves = 1});
  }
  Solved s = Solve(
      4, [](double&) { return 1.0; }, [](double&) { return std::nan(""); });
  EXPECT_EQ(s.status.code(), ErrorCode::kNumerical);
  // The load of node 1 (the right half of cell 0, the left of cell 1).
  ExpectWork(s.work, {.coefficient_evaluations = 8,
                      .source_evaluations = 8,
                      .cells_assembled = 2,
                      .linear_solves = 0,
                      .linear_unknowns = 0,
                      .elliptic_solves = 1,
                      .failed_elliptic_solves = 1});
  // Node values that overflow in the elimination: a = 1e307, u(1) = 1e308.
  Solved big = Solve(4, [](double&) { return 1e307; }, f, 0.0, 1e308);
  EXPECT_EQ(big.status.code(), ErrorCode::kNumerical);
  ExpectWork(big.work, {.coefficient_evaluations = 16,
                        .source_evaluations = 24,
                        .cells_assembled = 4,
                        .linear_solves = 1,
                        .linear_unknowns = 3,
                        .elliptic_solves = 1,
                        .failed_elliptic_solves = 1});
}

TEST(Recover, RefusesInvalidArgumentsWithoutChangingTheValue) {
  const auto a = [](double&) { return 1.0; };
  const auto f = [](double&) { return 1.0; };
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  std::vector<double> u(5, 1.0);
  std::vector<double> q(4, 1.0);
  SpaceWork work;
  double value = 7.0;
  for (const double x : {-0.1, 1.1}) {
    EXPECT_EQ(RecoverFlux(mesh, ViewOf(q), f, {}, x, value, work).code(),
              ErrorCode::kIndex);
    EXPECT_EQ(RecoverGradient(mesh, ViewOf(q), a, f, {}, x, value, work).code(),
              ErrorCode::kIndex);
    EXPECT_EQ(RecoverSolution(mesh, ViewOf(u), x, value).code(),
              ErrorCode::kIndex);
  }
  EXPECT_EQ(
      RecoverFlux(mesh, ViewOf(q), f, {}, std::nan(""), value, work).code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(RecoverSolution(mesh, ViewOf(u), std::nan(""), value).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RecoverFlux(mesh, ViewOf(u), f, {}, 0.5, value, work).code(),
            ErrorCode::kShape);
  EXPECT_EQ(RecoverSolution(mesh, ViewOf(q), 0.5, value).code(),
            ErrorCode::kShape);
  EXPECT_EQ(RecoverFlux(mesh, ViewOf(q, MemorySpace::kDevice), f, {}, 0.5,
                        value, work)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(RecoverFlux(mesh, ViewOf(q), f, {0}, 0.5, value, work).code(),
            ErrorCode::kInvalidArgument);
  Result<UniformMesh> ring =
      MakeUniformMesh(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  ASSERT_TRUE(ring.ok());
  EXPECT_EQ(RecoverSolution(*ring, ViewOf(q), 0.5, value).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RecoverFlux(*ring, ViewOf(q), f, {}, 0.5, value, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(value, 7.0);
  EXPECT_EQ(work.source_evaluations, 0);
  // A coefficient that is not positive at the point.
  EXPECT_EQ(
      RecoverGradient(
          mesh, ViewOf(q), [](double&) { return 0.0; }, f, {}, 0.5, value, work)
          .code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(value, 7.0);
}

}  // namespace
}  // namespace imce
