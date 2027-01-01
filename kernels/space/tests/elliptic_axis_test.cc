// SPDX-License-Identifier: Apache-2.0
// Tests of the GridAxis overloads of SolveElliptic() and the recovery
// functions (M1 layer end, callers-only migration; the UniformMesh
// overloads and their tests in elliptic_test.cc are unchanged):
// - agreement with the UniformMesh overload on the inputs of
//   elliptic_test.cc, on the axis of the same mesh (MakeAxis()) and on the
//   uniform axis with its ends (MakeUniformAxis()), to a stated tolerance,
//   with the same status and the same work counts;
// - on graded axes, where the UniformMesh overload has no counterpart,
//   against exact solutions written in the test: the constant medium of
//   benchmark B (exact at the nodes and, for the flux, at the centres) and
//   the manufactured solution of elliptic_test.cc (order 2 at the nodes);
// - the refusals of the axis overloads.
// No expected value comes from IMCE.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"
#include "space_test_support.h"

// A callable whose namespace declares functions with the names and
// parameters of the solver's internal steps (exact matches, not templates),
// which argument-dependent lookup would prefer to them if the solver called
// them unqualified.
namespace adl_probe {
struct One {
  double operator()(double& /*x*/) const { return 1.0; }
};
inline double Apply(One& /*f*/, double /*from*/, double /*to*/,
                    const imce::QuadratureRule& /*rule*/,
                    std::int64_t& /*calls*/) noexcept {
  return std::nan("");
}
inline imce::Status Assemble(const imce::GridAxis& /*mesh*/, One& /*a*/,
                             One& /*f*/, const imce::QuadratureRule& /*rule*/,
                             const imce::ArrayView<double, 1>& /*solution*/,
                             const imce::ArrayView<double, 1>& /*flux*/,
                             imce::SpaceWork& /*work*/) noexcept {
  return imce::Status(imce::ErrorCode::kNumerical, "adl_probe::Assemble");
}
inline imce::Status RecoverFluxOn(const imce::GridAxis& /*mesh*/,
                                  const imce::ArrayView<double, 1>& /*flux*/,
                                  One& /*source*/,
                                  const imce::EllipticOptions& /*options*/,
                                  double /*x*/, double& /*value*/,
                                  imce::SpaceWork& /*work*/) noexcept {
  return imce::Status(imce::ErrorCode::kNumerical, "adl_probe::RecoverFluxOn");
}
}  // namespace adl_probe

namespace imce {
namespace {

using space_test::Mesh;
using space_test::Order;
using space_test::ViewOf;

constexpr double kPi = std::numbers::pi;

// Agreement with the UniformMesh overload. The nodes are the same; a cell
// centre of the axis may differ from UniformMesh::Centre() by an ulp
// (1.2e-16 on [0, 1]), which moves a load by |f| times that (|f| < 200
// here: about 2.4e-14) and a node value by at most the load change times
// the norm of the inverse of the tridiagonal matrix, N / (8 min a) <= 160
// for N = 1280 and a >= 1: below 4e-12. The tolerance keeps a factor 25
// above that for the rounding of the two eliminations.
constexpr double kAgreementTolerance = 1e-10;
// Exact solutions on graded axes: a few units in the last place of node
// values below 0.08 and fluxes below 1/2, after at most 64 eliminations.
constexpr double kExactValueTolerance = 1e-14;
constexpr double kExactFluxTolerance = 1e-13;
// The observed order at the nodes must be within this of 2.
constexpr double kOrderTolerance = 0.05;

// As in elliptic_test.cc: a(x) = 2 + sin(2 pi x / 0.3), u(x) = sin(pi x).
struct Manufactured {
  static constexpr double kWave = 2.0 * kPi / 0.3;
  static double A(double x) { return 2.0 + std::sin(kWave * x); }
  static double DA(double x) { return kWave * std::cos(kWave * x); }
  static double U(double x) { return std::sin(kPi * x); }
  static double DU(double x) { return kPi * std::cos(kPi * x); }
  static double D2U(double x) { return -kPi * kPi * std::sin(kPi * x); }
  static double F(double x) { return -((DA(x) * DU(x)) + (A(x) * D2U(x))); }
};

auto ManufacturedA() {
  return [](double& x) { return Manufactured::A(x); };
}
auto ManufacturedF() {
  return [](double& x) { return Manufactured::F(x); };
}

// The outputs of one solve.
struct Outputs {
  std::vector<double> solution;
  std::vector<double> flux;
  std::vector<double> scratch;
  SpaceWork work;
  Status status;
};

Outputs Sized(extent_t cells) {
  const auto n = static_cast<std::size_t>(cells);
  return {std::vector<double>(n + 1, 0.0), std::vector<double>(n, 0.0),
          std::vector<double>(n + 1, 0.0), SpaceWork{}, Status::Ok()};
}

template <class M, class A, class F>
Outputs SolveOn(const M& mesh, A coefficient, F source, double left = 0.0,
                double right = 0.0) {
  Outputs out = Sized(mesh.cells());
  out.status = SolveElliptic(mesh, coefficient, source, left, right, {},
                             ViewOf(out.solution), ViewOf(out.flux),
                             ViewOf(out.scratch), out.work);
  return out;
}

void ExpectSameWork(const SpaceWork& a, const SpaceWork& b) {
  EXPECT_EQ(a.elliptic_solves, b.elliptic_solves);
  EXPECT_EQ(a.failed_elliptic_solves, b.failed_elliptic_solves);
  EXPECT_EQ(a.cells_assembled, b.cells_assembled);
  EXPECT_EQ(a.coefficient_evaluations, b.coefficient_evaluations);
  EXPECT_EQ(a.source_evaluations, b.source_evaluations);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
  EXPECT_EQ(a.linear_unknowns, b.linear_unknowns);
}

template <class A, class F>
void ExpectAgreement(extent_t cells, A coefficient, F source, double left,
                     double right, const std::vector<double>& points) {
  const UniformMesh mesh = Mesh(0.0, 1.0, cells);
  Result<GridAxis> from_mesh = MakeAxis(mesh);
  Result<GridAxis> uniform = MakeUniformAxis(0.0, 1.0, cells);
  ASSERT_TRUE(from_mesh.ok());
  ASSERT_TRUE(uniform.ok());
  Outputs old = SolveOn(mesh, coefficient, source, left, right);
  ASSERT_TRUE(old.status.ok()) << old.status.message();
  for (const GridAxis* axis : {&*from_mesh, &*uniform}) {
    Outputs now = SolveOn(*axis, coefficient, source, left, right);
    ASSERT_TRUE(now.status.ok()) << now.status.message();
    ExpectSameWork(now.work, old.work);
    for (std::size_t i = 0; i < old.solution.size(); ++i) {
      EXPECT_NEAR(now.solution[i], old.solution[i], kAgreementTolerance)
          << cells << " " << i;
    }
    EXPECT_EQ(now.solution.front(), left);
    EXPECT_EQ(now.solution.back(), right);
    for (std::size_t i = 0; i < old.flux.size(); ++i) {
      EXPECT_NEAR(now.flux[i], old.flux[i], kAgreementTolerance)
          << cells << " " << i;
    }
    for (const double x : points) {
      double u_old = 0.0;
      double u_now = 0.0;
      double q_old = 0.0;
      double q_now = 0.0;
      double g_old = 0.0;
      double g_now = 0.0;
      SpaceWork w_old;
      SpaceWork w_now;
      ASSERT_TRUE(RecoverSolution(mesh, ViewOf(old.solution), x, u_old).ok());
      ASSERT_TRUE(RecoverSolution(*axis, ViewOf(now.solution), x, u_now).ok());
      ASSERT_TRUE(
          RecoverFlux(mesh, ViewOf(old.flux), source, {}, x, q_old, w_old)
              .ok());
      ASSERT_TRUE(
          RecoverFlux(*axis, ViewOf(now.flux), source, {}, x, q_now, w_now)
              .ok());
      ASSERT_TRUE(RecoverGradient(mesh, ViewOf(old.flux), coefficient, source,
                                  {}, x, g_old, w_old)
                      .ok());
      ASSERT_TRUE(RecoverGradient(*axis, ViewOf(now.flux), coefficient, source,
                                  {}, x, g_now, w_now)
                      .ok());
      EXPECT_NEAR(u_now, u_old, kAgreementTolerance) << cells << " " << x;
      EXPECT_NEAR(q_now, q_old, kAgreementTolerance) << cells << " " << x;
      EXPECT_NEAR(g_now, g_old, kAgreementTolerance) << cells << " " << x;
      ExpectSameWork(w_now, w_old);
    }
  }
}

std::vector<double> TestPoints() {
  // The nodes j / 40 and the points (3 j + 1) / 120 of elliptic_test.cc.
  std::vector<double> points;
  for (int j = 0; j <= 40; ++j) {
    points.push_back(j / 40.0);
  }
  for (int j = 0; j < 40; ++j) {
    points.push_back((3.0 * j + 1.0) / 120.0);
  }
  return points;
}

TEST(SolveEllipticOnAGridAxis, AgreesWithTheUniformMeshOverload) {
  const std::vector<double> points = TestPoints();
  for (extent_t cells = 40; cells <= 1280; cells *= 2) {
    ExpectAgreement(cells, ManufacturedA(), ManufacturedF(), 0.0, 0.0, points);
  }
  const double sqrt3 = std::numbers::sqrt3;
  for (const extent_t cells : {1, 2, 8, 64}) {
    ExpectAgreement(
        cells, [sqrt3](double&) { return sqrt3; }, [](double&) { return 1.0; },
        0.0, 0.0, points);
  }
  ExpectAgreement(
      16, [](double& x) { return 1.0 + x; }, [](double&) { return 0.0; }, 1.0,
      3.0, points);
}

// The graded nodes x_j = t_j - 0.05 sin(2 pi t_j), t_j = j / N: a smooth,
// strictly increasing map of [0, 1] onto itself (its derivative is at
// least 1 - 0.1 pi > 0.68), with x_0 = 0 and x_N = 1 exactly.
GridAxis Graded(extent_t cells) {
  std::vector<double> nodes(static_cast<std::size_t>(cells) + 1);
  for (index_t j = 0; j <= cells; ++j) {
    const double t = static_cast<double>(j) / static_cast<double>(cells);
    nodes[static_cast<std::size_t>(j)] = t - (0.05 * std::sin(2.0 * kPi * t));
  }
  nodes.front() = 0.0;
  nodes.back() = 1.0;
  Result<GridAxis> axis = MakeAxis(std::span<const double>(nodes));
  EXPECT_TRUE(axis.ok()) << axis.status().message();
  return std::move(*axis);
}

TEST(SolveEllipticOnAGridAxis, IsExactOnTheEffectiveMediumOnAGradedAxis) {
  // a = sqrt 3, f = 1: u = x (1 - x) / (2 sqrt 3) at the nodes, the flux
  // q = 1/2 - x at the axis's centres (the chord slope of a quadratic is
  // its derivative at the midpoint).
  const double sqrt3 = std::numbers::sqrt3;
  for (const extent_t cells : {1, 2, 8, 64}) {
    const GridAxis axis = Graded(cells);
    ASSERT_FALSE(axis.uniform());
    Outputs s = SolveOn(
        axis, [sqrt3](double&) { return sqrt3; }, [](double&) { return 1.0; });
    ASSERT_TRUE(s.status.ok()) << cells;
    for (index_t i = 0; i <= cells; ++i) {
      const double x = axis.Node(i);
      EXPECT_NEAR(s.solution[static_cast<std::size_t>(i)],
                  x * (1.0 - x) / (2.0 * sqrt3), kExactValueTolerance)
          << cells << " " << i;
    }
    for (index_t i = 0; i < cells; ++i) {
      EXPECT_NEAR(s.flux[static_cast<std::size_t>(i)], 0.5 - axis.Centre(i),
                  kExactFluxTolerance)
          << cells << " " << i;
    }
  }
}

TEST(SolveEllipticOnAGridAxis, ShowsOrderTwoAtTheNodesOnAGradedAxis) {
  const auto node_error = [](extent_t cells) {
    const GridAxis axis = Graded(cells);
    Outputs s = SolveOn(axis, ManufacturedA(), ManufacturedF());
    EXPECT_TRUE(s.status.ok()) << s.status.message();
    double error = 0.0;
    for (index_t i = 0; i <= cells; ++i) {
      const double u = s.solution[static_cast<std::size_t>(i)];
      EXPECT_TRUE(std::isfinite(u)) << cells << " " << i;
      error = std::fmax(error, std::fabs(u - Manufactured::U(axis.Node(i))));
    }
    return error;
  };
  double coarse = node_error(80);
  for (extent_t cells = 160; cells <= 1280; cells *= 2) {
    const double fine = node_error(cells);
    EXPECT_NEAR(Order(coarse, fine), 2.0, kOrderTolerance) << cells;
    EXPECT_GT(fine, 1e-8) << cells;  // clear of rounding
    coarse = fine;
  }
}

TEST(SolveEllipticOnAGridAxis, RefusesWithoutChangingAnything) {
  const auto expect = [](const Status& status, ErrorCode code,
                         std::string_view message) {
    EXPECT_EQ(status.code(), code) << message;
    EXPECT_EQ(status.message(), message);
  };
  const auto one = [](double&) { return 1.0; };
  // Each function on an axis it refuses: every output vector, the value
  // and all seven work counters stay as they were (non-zero sentinels).
  const auto refuse_all = [&](const GridAxis& refused, extent_t cells,
                              std::string_view message) {
    SCOPED_TRACE(message);
    Outputs o = Sized(cells);
    for (std::vector<double>* v : {&o.solution, &o.flux, &o.scratch}) {
      for (double& x : *v) {
        x = 3.5;
      }
    }
    o.work.elliptic_solves = 1;
    o.work.failed_elliptic_solves = 2;
    o.work.cells_assembled = 3;
    o.work.coefficient_evaluations = 4;
    o.work.source_evaluations = 5;
    o.work.linear_solves = 6;
    o.work.linear_unknowns = 7;
    const Outputs before = o;
    double value = -7.0;
    // Checked after each call.
    const auto unchanged = [&](const char* call) {
      SCOPED_TRACE(call);
      EXPECT_EQ(value, -7.0);
      EXPECT_EQ(o.solution, before.solution);
      EXPECT_EQ(o.flux, before.flux);
      EXPECT_EQ(o.scratch, before.scratch);
      ExpectSameWork(o.work, before.work);
    };
    expect(SolveElliptic(refused, one, one, 0.0, 0.0, {}, ViewOf(o.solution),
                         ViewOf(o.flux), ViewOf(o.scratch), o.work),
           ErrorCode::kInvalidArgument, message);
    unchanged("SolveElliptic");
    expect(RecoverFlux(refused, ViewOf(o.flux), one, {}, 0.5, value, o.work),
           ErrorCode::kInvalidArgument, message);
    unchanged("RecoverFlux");
    expect(RecoverGradient(refused, ViewOf(o.flux), one, one, {}, 0.5, value,
                           o.work),
           ErrorCode::kInvalidArgument, message);
    unchanged("RecoverGradient");
    expect(RecoverSolution(refused, ViewOf(o.solution), 0.5, value),
           ErrorCode::kInvalidArgument, message);
    unchanged("RecoverSolution");
  };
  refuse_all(GridAxis{}, 1, "the axis has no cells");
  Result<GridAxis> periodic =
      MakeUniformAxis(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  ASSERT_TRUE(periodic.ok());
  refuse_all(*periodic, 4, "the elliptic problem needs a bounded mesh");
}

TEST(SolveEllipticOnAGridAxis, RefusesPointsWithoutChangingAnything) {
  const auto one = [](double&) { return 1.0; };
  double value = -7.0;
  // A point inside [0, 1] but below the numeric domain of the axis
  // (GridAxis::Locate()), and points outside the axis.
  const GridAxis axis = Graded(4);
  Outputs s = SolveOn(axis, one, one);
  ASSERT_TRUE(s.status.ok());
  const Outputs solved = s;
  // Checked after each call: the value, the vectors and the work.
  const auto unchanged = [&](double x, const char* call) {
    SCOPED_TRACE(call);
    EXPECT_EQ(value, -7.0) << x;
    EXPECT_EQ(s.solution, solved.solution) << x;
    EXPECT_EQ(s.flux, solved.flux) << x;
    ExpectSameWork(s.work, solved.work);
  };
  for (const double x : {1e-310, -0.5, 1.5, std::nan("")}) {
    const ErrorCode code = (x == -0.5 || x == 1.5)
                               ? ErrorCode::kIndex
                               : ErrorCode::kInvalidArgument;
    EXPECT_EQ(RecoverSolution(axis, ViewOf(s.solution), x, value).code(), code)
        << x;
    unchanged(x, "RecoverSolution");
    EXPECT_EQ(
        RecoverFlux(axis, ViewOf(s.flux), one, {}, x, value, s.work).code(),
        code)
        << x;
    unchanged(x, "RecoverFlux");
    EXPECT_EQ(
        RecoverGradient(axis, ViewOf(s.flux), one, one, {}, x, value, s.work)
            .code(),
        code)
        << x;
    unchanged(x, "RecoverGradient");
  }
}

// The internal steps of the GridAxis overloads are called qualified: a
// callable whose namespace declares same-named functions gets the same
// results and work as a lambda computing the same values, for the solve,
// the flux recovery and the gradient recovery. (The UniformMesh functions
// are unchanged from before this change and are not tested here.)
TEST(SolveEllipticOnAGridAxis, CallsItsOwnStepsWhateverTheCallable) {
  const GridAxis axis = Graded(4);
  const auto one = [](double&) { return 1.0; };
  const Outputs expected = SolveOn(axis, one, one);
  ASSERT_TRUE(expected.status.ok());
  const Outputs probed = SolveOn(axis, adl_probe::One{}, adl_probe::One{});
  ASSERT_TRUE(probed.status.ok()) << probed.status.message();
  EXPECT_EQ(probed.solution, expected.solution);
  EXPECT_EQ(probed.flux, expected.flux);
  ExpectSameWork(probed.work, expected.work);
  Outputs q = probed;
  adl_probe::One source;
  double with_probe = 0.0;
  double with_lambda = 0.0;
  SpaceWork w_probe;
  SpaceWork w_lambda;
  ASSERT_TRUE(
      RecoverFlux(axis, ViewOf(q.flux), source, {}, 0.3, with_probe, w_probe)
          .ok());
  ASSERT_TRUE(
      RecoverFlux(axis, ViewOf(q.flux), one, {}, 0.3, with_lambda, w_lambda)
          .ok());
  EXPECT_EQ(with_probe, with_lambda);
  ExpectSameWork(w_probe, w_lambda);
  // The gradient recovery calls the flux recovery as its own step, at a
  // point that is not a centre (so the source is integrated).
  adl_probe::One coefficient;
  double gradient_probe = 0.0;
  double gradient_lambda = 0.0;
  SpaceWork g_probe;
  SpaceWork g_lambda;
  ASSERT_TRUE(RecoverGradient(axis, ViewOf(q.flux), coefficient, source, {},
                              0.3, gradient_probe, g_probe)
                  .ok());
  ASSERT_TRUE(RecoverGradient(axis, ViewOf(q.flux), one, one, {}, 0.3,
                              gradient_lambda, g_lambda)
                  .ok());
  EXPECT_EQ(gradient_probe, gradient_lambda);
  EXPECT_GT(g_lambda.source_evaluations, 0);
  ExpectSameWork(g_probe, g_lambda);
}

}  // namespace
}  // namespace imce
