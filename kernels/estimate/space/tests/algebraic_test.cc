// SPDX-License-Identifier: Apache-2.0
// BoundTridiagonalAlgebraicError() against algebraic errors known
// independently of it (CTX-K-ESTIMATE-SPACE A1). For random systems built
// from an exact solution whose loads are exact in double, the test
// perturbs that solution by a known vector and checks that the bound is at
// least the true error of the node values and of the fluxes, computed in
// long double. It checks the bound worked by hand where the
// Green's function bound R/4 is attained (one residual at the middle of a
// uniform chain), the rounding allowance on unperturbed solutions, a solve
// of kernels.space perturbed as an iterative solver stopped early would
// leave it, every refusal with the outputs unchanged, and the work counts.
#include "imce/kernels/estimate/algebraic.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

#include "estimate_space_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce {
namespace {

using estimate_space_test::AssembleTwoPoint;
using estimate_space_test::ExpectSameWork;
using estimate_space_test::SeededWork;
using estimate_space_test::TwoPointSystem;
using estimate_space_test::ViewOf;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

struct Bounded {
  Status status;
  TridiagonalAlgebraicBound bound;
  SpatialEstimateWork work;
};

Bounded Bound(std::vector<double> k, std::vector<double> f,
              std::vector<double> u) {
  Bounded out;
  out.status = BoundTridiagonalAlgebraicError(ViewOf(k), ViewOf(f), ViewOf(u),
                                              out.bound, out.work);
  return out;
}

// max |u*_i - u_i| and max |q*_i - q_i|, in long double.
std::pair<long double, long double> TrueErrors(const std::vector<double>& k,
                                               const std::vector<double>& exact,
                                               const std::vector<double>& u) {
  long double node = 0.0L;
  long double flux = 0.0L;
  for (std::size_t i = 0; i < u.size(); ++i) {
    node = std::max(node, std::fabs(static_cast<long double>(exact[i]) - u[i]));
  }
  for (std::size_t i = 0; i < k.size(); ++i) {
    const long double exact_flux =
        k[i] * (static_cast<long double>(exact[i + 1]) - exact[i]);
    const long double flux_i =
        k[i] * (static_cast<long double>(u[i + 1]) - u[i]);
    flux = std::max(flux, std::fabs(exact_flux - flux_i));
  }
  return {node, flux};
}

// Two cells of conductance 1, F_1 = 1, u = 0: r_1 = 1, R = 2, so
// beta = R/4 |r_1| = 1/2, which is the error itself (u*_1 = 1/2): the
// Green's function bound is attained. The flux bound is 2 k_max beta = 1;
// the flux errors are 1/2.
TEST(BoundTridiagonalAlgebraicError, IsAttainedAtTheMiddleOfAUniformChain) {
  const Bounded out = Bound({1.0, 1.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 0.0});
  ASSERT_TRUE(out.status.ok()) << out.status.message();
  // The rounding allowance adds 8 2^-53 |F_1| and four least subnormals.
  EXPECT_GE(out.bound.solution, 0.5);
  EXPECT_LE(out.bound.solution, 0.5 * (1.0 + 1e-14));
  EXPECT_GE(out.bound.flux, 1.0);
  EXPECT_LE(out.bound.flux, 1.0 + 1e-14);
  EXPECT_EQ(out.work.residuals, 1U);
  EXPECT_EQ(out.work.algebraic_bounds, 1U);
}

TEST(BoundTridiagonalAlgebraicError, IsZeroForOneCell) {
  const Bounded out = Bound({3.0}, {kNan, kNan}, {1.0, 2.0});
  ASSERT_TRUE(out.status.ok());
  EXPECT_EQ(out.bound.solution, 0.0);
  EXPECT_EQ(out.bound.flux, 0.0);
  EXPECT_EQ(out.work.residuals, 0U);
  EXPECT_EQ(out.work.algebraic_bounds, 1U);
}

// Random systems whose exact solution is known exactly: conductances
// m 2^e (m in 1..64, e in -4..4), an exact solution u* on the grid 2^-30
// in [-2, 2] (end values included), and the loads F = A u* computed in
// double, which is exact for these values (every product has at most 42
// significant bits and every sum stays within 53). The approximate
// solution is u* plus a perturbation of scale 1e-3, 1e-6 or 1e-12 at the
// interior nodes, or u* itself. N in {2, 3, 7, 40, 500}.
TEST(BoundTridiagonalAlgebraicError, BoundsTheTrueErrorOfRandomSystems) {
  std::mt19937_64 random(20261222);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  std::uniform_int_distribution<int> mantissa(1, 64);
  std::uniform_int_distribution<int> exponent(-4, 4);
  std::uniform_int_distribution<std::int64_t> grid(-(std::int64_t{1} << 31),
                                                   std::int64_t{1} << 31);
  int cases = 0;
  for (const std::size_t n : {2, 3, 7, 40, 500}) {
    for (const double scale : {1e-3, 1e-6, 1e-12, 0.0}) {
      for (int trial = 0; trial < 20; ++trial) {
        std::vector<double> k(n);
        std::vector<double> exact(n + 1);
        std::vector<double> f(n + 1, 0.0);
        for (std::size_t i = 0; i < n; ++i) {
          k[i] = std::ldexp(static_cast<double>(mantissa(random)),
                            exponent(random));
        }
        for (std::size_t i = 0; i <= n; ++i) {
          exact[i] = std::ldexp(static_cast<double>(grid(random)), -30);
        }
        for (std::size_t i = 1; i < n; ++i) {
          // -q_i + q_{i-1}, exact.
          f[i] = (k[i - 1] * (exact[i] - exact[i - 1])) -
                 (k[i] * (exact[i + 1] - exact[i]));
        }
        std::vector<double> u = exact;
        for (std::size_t i = 1; i < n; ++i) {
          u[i] += scale * unit(random);
        }
        const auto [node, flux] = TrueErrors(k, exact, u);
        const Bounded out = Bound(k, f, u);
        ASSERT_TRUE(out.status.ok()) << out.status.message();
        EXPECT_GE(static_cast<long double>(out.bound.solution), node)
            << n << " " << scale << " " << trial;
        EXPECT_GE(static_cast<long double>(out.bound.flux), flux)
            << n << " " << scale << " " << trial;
        if (scale == 0.0) {
          // The residual is exactly zero: only the documented allowance
          // remains, R/4 sum_j (8 2^-53 (|F_j| + |q_j| + |q_{j-1}|) + 4
          // 2^-1074), here in long double.
          long double resistance = 0.0L;
          for (const double conductance : k) {
            resistance += 1.0L / conductance;
          }
          long double allowance = 0.0L;
          for (std::size_t j = 1; j < n; ++j) {
            const long double right =
                k[j] * (static_cast<long double>(u[j + 1]) - u[j]);
            const long double left =
                k[j - 1] * (static_cast<long double>(u[j]) - u[j - 1]);
            allowance += (8.0L * 0x1p-53L *
                          (std::fabs(static_cast<long double>(f[j])) +
                           std::fabs(right) + std::fabs(left))) +
                         (4.0L * 0x1p-1074L);
          }
          const long double expected = resistance / 4.0L * allowance;
          EXPECT_GE(static_cast<long double>(out.bound.solution), expected);
          EXPECT_LE(static_cast<long double>(out.bound.solution),
                    expected * (1.0L + 1e-12L))
              << n << " " << trial;
        } else {
          EXPECT_GT(node, 0.0L);
        }
        EXPECT_EQ(out.work.residuals, n - 1);
        ++cases;
      }
    }
  }
  EXPECT_EQ(cases, 400);
}

// A solve of kernels.space (a = 2 + sin(2 pi x / 0.3), f = 1, N = 200)
// whose interior values are then shifted by delta sin(pi x_i), as an
// iterative solver stopped early would leave an error of that size: the
// bound, on the system assembled here from the scheme's formulas, is at
// least delta max sin(pi x_i) (the true error differs from the
// perturbation only by the solve's own algebraic error, below 1e-12, and
// the bound is several times the true error), and the unperturbed solve
// gets a bound below 1e-12.
TEST(BoundTridiagonalAlgebraicError, CatchesAPerturbedSolveOfKernelsSpace) {
  constexpr extent_t kCells = 200;
  const auto a = [](double x) {
    return 2.0 + std::sin(2.0 * std::numbers::pi * x / 0.3);
  };
  const auto f = [](double /*x*/) { return 1.0; };
  const TwoPointSystem system = AssembleTwoPoint(kCells, a, f);
  std::vector<double> u(kCells + 1);
  std::vector<double> q(kCells);
  std::vector<double> scratch(kCells + 1);
  SpaceWork space_work;
  const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, kCells);
  ASSERT_TRUE(mesh.ok());
  ASSERT_TRUE(SolveElliptic(
                  *mesh, [&](double& x) { return a(x); },
                  [&](double& x) { return f(x); }, 0.0, 0.0, {}, ViewOf(u),
                  ViewOf(q), ViewOf(scratch), space_work)
                  .ok());
  const Bounded exact = Bound(system.conductances, system.loads, u);
  ASSERT_TRUE(exact.status.ok());
  EXPECT_LT(exact.bound.solution, 1e-12);
  for (const double delta : {1e-4, 1e-8}) {
    std::vector<double> perturbed = u;
    double largest = 0.0;
    for (extent_t i = 1; i < kCells; ++i) {
      const double shift = delta * std::sin(std::numbers::pi * mesh->Node(i));
      perturbed[static_cast<std::size_t>(i)] += shift;
      largest = std::max(largest, std::fabs(shift));
    }
    const Bounded out = Bound(system.conductances, system.loads, perturbed);
    ASSERT_TRUE(out.status.ok());
    EXPECT_GE(out.bound.solution, largest) << delta;
    std::printf("perturbation %.0e: bound / perturbation %.3f\n", delta,
                out.bound.solution / largest);
  }
}

TEST(BoundTridiagonalAlgebraicError, RefusesInvalidInputsUnchanged) {
  struct Case {
    std::vector<double> k, f, u;
    ErrorCode code;
  };
  const std::vector<double> u3{0.0, 1.0, 0.0};
  const std::vector<double> f3{0.0, 1.0, 0.0};
  std::vector<Case> cases{
      {{}, {0.0}, {0.0}, ErrorCode::kShape},
      {{1.0, 1.0}, {0.0, 1.0}, u3, ErrorCode::kShape},
      {{1.0, 1.0}, f3, {0.0, 1.0}, ErrorCode::kShape},
      {{1.0, 1.0}, f3, {0.0, 1.0, 0.0, 0.0}, ErrorCode::kShape},
  };
  for (const double bad : {0.0, -0.0, -1.0, kNan, kInf}) {
    cases.push_back({{1.0, bad}, f3, u3, ErrorCode::kInvalidArgument});
  }
  for (const double bad : {kNan, kInf, -kInf}) {
    for (std::size_t i = 0; i < 3; ++i) {
      std::vector<double> u = u3;
      u[i] = bad;
      cases.push_back({{1.0, 1.0}, f3, u, ErrorCode::kInvalidArgument});
    }
    cases.push_back(
        {{1.0, 1.0}, {0.0, bad, 0.0}, u3, ErrorCode::kInvalidArgument});
  }
  for (Case& c : cases) {
    TridiagonalAlgebraicBound bound{7.0, 8.0};
    SpatialEstimateWork work = SeededWork();
    EXPECT_EQ(BoundTridiagonalAlgebraicError(ViewOf(c.k), ViewOf(c.f),
                                             ViewOf(c.u), bound, work)
                  .code(),
              c.code);
    EXPECT_EQ(bound.solution, 7.0);
    EXPECT_EQ(bound.flux, 8.0);
    ExpectSameWork(work, SeededWork());
  }
  // Memory labelled as the device's, for each vector.
  for (int which = 0; which < 3; ++which) {
    std::vector<double> k{1.0, 1.0};
    std::vector<double> f = f3;
    std::vector<double> u = u3;
    TridiagonalAlgebraicBound bound{7.0, 8.0};
    SpatialEstimateWork work = SeededWork();
    EXPECT_EQ(
        BoundTridiagonalAlgebraicError(
            ViewOf(k, which == 0 ? MemorySpace::kDevice : MemorySpace::kHost),
            ViewOf(f, which == 1 ? MemorySpace::kDevice : MemorySpace::kHost),
            ViewOf(u, which == 2 ? MemorySpace::kDevice : MemorySpace::kHost),
            bound, work)
            .code(),
        ErrorCode::kMemoryAccess);
    EXPECT_EQ(bound.solution, 7.0);
    EXPECT_EQ(bound.flux, 8.0);
    ExpectSameWork(work, SeededWork());
  }
}

// Conductances 1e-308 give R = 2e308, which overflows: kNumerical, with
// the one residual computed charged (R10). A work count without room gives
// kOverflow. Both leave the bound unchanged.
TEST(BoundTridiagonalAlgebraicError, RefusesAnInfiniteBoundOrAFullCount) {
  TridiagonalAlgebraicBound bound{7.0, 8.0};
  SpatialEstimateWork work = SeededWork();
  std::vector<double> k{1e-308, 1e-308};
  std::vector<double> f{0.0, 1.0, 0.0};
  std::vector<double> u{0.0, 0.0, 0.0};
  EXPECT_EQ(BoundTridiagonalAlgebraicError(ViewOf(k), ViewOf(f), ViewOf(u),
                                           bound, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(bound.solution, 7.0);
  EXPECT_EQ(bound.flux, 8.0);
  SpatialEstimateWork charged = SeededWork();
  ++charged.residuals;
  ExpectSameWork(work, charged);
  k = {1.0, 1.0};
  for (const bool residuals : {true, false}) {
    SpatialEstimateWork full = SeededWork();
    (residuals ? full.residuals : full.algebraic_bounds) =
        std::numeric_limits<std::uint64_t>::max();
    const SpatialEstimateWork before = full;
    EXPECT_EQ(BoundTridiagonalAlgebraicError(ViewOf(k), ViewOf(f), ViewOf(u),
                                             bound, full)
                  .code(),
              ErrorCode::kOverflow);
    EXPECT_EQ(bound.solution, 7.0);
    EXPECT_EQ(bound.flux, 8.0);
    ExpectSameWork(full, before);
  }
}

}  // namespace
}  // namespace imce
