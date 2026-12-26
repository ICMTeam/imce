// SPDX-License-Identifier: Apache-2.0
// Solve() of solvers.elliptic as the composition of its kernels (CTX-S-ELLIPTIC
// A1): the delivered results are those of SolveElliptic() and its recovery
// on 4N cells (the fine coefficient, or the effective coefficient of
// EffectiveCoefficient()), bit for bit; the algebraic bound of each
// quantity is that of BoundTridiagonalAlgebraicError() on the system the
// documented formulas give; the model-error bounds are those of
// BoundPeriodicModelError() with Q = |a* (u_r - u_l)| / L + F L / 2; the
// work counts are exact and match the calls of the coefficient and the
// source; every refusal leaves the solution unchanged and charges nothing;
// a failure after the checks leaves the results unchanged and counts the
// work done.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "elliptic_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/algebraic.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/model_error.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/effective.h"
#include "imce/kernels/multiscale/work.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"
#include "imce/solvers/elliptic/periodic_diffusion.h"

namespace imce {
namespace {

using elliptic_test::kPi;
using elliptic_test::SolveAt;
using elliptic_test::SolveRun;
using elliptic_test::Value;
using elliptic_test::ViewOf;

// A coefficient and a source that count their calls: a = 2 + sin(2 pi x /
// eps) + offset, f = 1 + x.
struct Counted {
  double eps = 0.25;
  double offset = 0.0;
  mutable std::int64_t coefficient_calls = 0;
  mutable std::int64_t source_calls = 0;
};
double CountedCoefficient(const void* data, double x) noexcept {
  const auto* counted = static_cast<const Counted*>(data);
  ++counted->coefficient_calls;
  return 2.0 + std::sin(2.0 * kPi * x / counted->eps) + counted->offset;
}
double CountedSource(const void* data, double x) noexcept {
  ++static_cast<const Counted*>(data)->source_calls;
  return 1.0 + x;
}

// The model of these tests: [0, 2] with u(0) = 1, u(2) = 3, a whole number
// of periods 0.25, 1 <= a <= 3, |f| <= 3.
PeriodicDiffusionModel CountedModel(const Counted* counted) {
  PeriodicDiffusionModel model;
  model.lower = 0.0;
  model.upper = 2.0;
  model.left_value = 1.0;
  model.right_value = 3.0;
  model.coefficient = &CountedCoefficient;
  model.coefficient_data = counted;
  model.source = &CountedSource;
  model.source_data = counted;
  model.coefficient_min = 1.0;
  model.coefficient_max = 3.0;
  model.period = counted->eps;
  model.whole_periods = true;
  model.source_max = 3.0;
  return model;
}

EllipticStrategy Strategy(EllipticStrategyKind kind) {
  EllipticStrategy strategy;
  strategy.kind = kind;
  strategy.coarse_cells = 64;
  strategy.resolved_cells = 64;
  strategy.difference_floor = 64.0 * 256.0 * 0x1p-52;
  strategy.period_nodes = 64;
  strategy.inverse_mean_error = 1e-14;
  return strategy;
}

// Observation points of [0, 2]: nodes of the three meshes (64, 128 and
// 256 cells), so that the interpolation error of the solution converges
// regularly, and at no cell centre, (6 j + 1) / 32 for j = 0..10.
std::vector<double> Points() {
  std::vector<double> x;
  x.reserve(11);
  for (int j = 0; j < 11; ++j) {
    x.push_back(((6.0 * j) + 1.0) / 32.0);
  }
  return x;
}

constexpr int kRulePoints = 4;  // EllipticStrategy's default rule

// The two-point system of the scheme of kernels.space on `cells` uniform
// cells of [lower, upper], from its documented formulas (elliptic.h): the
// conductance k_i = 1 / int_cell 1/a and the load F_i =
// int_{m_{i-1}}^{m_i} f, each half by the Gauss-Legendre rule.
struct TwoPointSystem {
  std::vector<double> conductances;
  std::vector<double> loads;
};
TwoPointSystem Assemble(const UniformMesh& mesh,
                        const std::function<double(double)>& a,
                        const std::function<double(double)>& f) {
  const Result<QuadratureRule> rule = MakeGaussLegendreRule(kRulePoints);
  const auto integrate = [&rule](const auto& g, double from, double to) {
    const double half = 0.5 * (to - from);
    const double middle = from + half;
    double sum = 0.0;
    for (int j = 0; j < rule->points(); ++j) {
      sum += rule->weight(j) * g(middle + (half * rule->node(j)));
    }
    return half * sum;
  };
  const auto n = static_cast<std::size_t>(mesh.cells());
  TwoPointSystem system{std::vector<double>(n), std::vector<double>(n + 1)};
  for (std::size_t i = 0; i < n; ++i) {
    const auto c = static_cast<index_t>(i);
    system.conductances[i] =
        1.0 / integrate([&a](double x) { return 1.0 / a(x); }, mesh.Node(c),
                        mesh.Node(c + 1));
    if (i > 0) {
      system.loads[i] = integrate(f, mesh.Centre(c - 1), mesh.Node(c)) +
                        integrate(f, mesh.Node(c), mesh.Centre(c));
    }
  }
  return system;
}

// The results of SolveElliptic() and its recovery on 4N cells with the
// coefficient `a` (the fine one, or the constant a*), and the algebraic
// bounds of that solve; expected bit for bit.
struct Direct {
  std::vector<double> values[4];
  TridiagonalAlgebraicBound algebraic;
};
Direct SolveDirectly(const PeriodicDiffusionModel& model, std::int64_t cells,
                     const std::function<double(double)>& a,
                     const std::vector<double>& x) {
  const Result<UniformMesh> mesh =
      MakeUniformMesh(model.lower, model.upper, cells);
  const auto n = static_cast<std::size_t>(cells);
  std::vector<double> u(n + 1);
  std::vector<double> q(n);
  std::vector<double> scratch(n + 1);
  const auto f = [&model](double y) {
    return model.source(model.source_data, y);
  };
  auto ka = [&a](double& y) { return a(y); };
  auto kf = [&f](double& y) { return f(y); };
  SpaceWork work;
  EXPECT_TRUE(SolveElliptic(*mesh, ka, kf, model.left_value, model.right_value,
                            {}, ViewOf(u), ViewOf(q), ViewOf(scratch), work)
                  .ok());
  Direct direct;
  for (const double p : x) {
    double value = 0.0;
    EXPECT_TRUE(RecoverSolution(*mesh, ViewOf(u), p, value).ok());
    direct.values[0].push_back(value);
    EXPECT_TRUE(
        RecoverGradient(*mesh, ViewOf(q), ka, kf, {}, p, value, work).ok());
    direct.values[2].push_back(value);
    EXPECT_TRUE(RecoverFlux(*mesh, ViewOf(q), kf, {}, p, value, work).ok());
    direct.values[3].push_back(value);
  }
  double sum = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    sum += 0.5 * (u[i] + u[i + 1]);
  }
  direct.values[1] = {sum / static_cast<double>(cells)};
  TwoPointSystem system = Assemble(*mesh, a, f);
  SpatialEstimateWork estimate_work;
  EXPECT_TRUE(BoundTridiagonalAlgebraicError(ViewOf(system.conductances),
                                             ViewOf(system.loads), ViewOf(u),
                                             direct.algebraic, estimate_work)
                  .ok());
  return direct;
}

double NextUp(double value) {
  return std::nextafter(value, std::numeric_limits<double>::infinity());
}

// The algebraic bound mesh doubling receives for quantity k.
double AlgebraicOf(const Direct& direct, std::size_t k, double least) {
  switch (k) {
    case 0:
    case 1:
      return direct.algebraic.solution;
    case 2:
      return NextUp(direct.algebraic.flux / least);
    default:
      return direct.algebraic.flux;
  }
}

TEST(FineStrategy, IsTheSchemeOfKernelsSpaceBitForBit) {
  Counted counted;
  const PeriodicDiffusionModel model = CountedModel(&counted);
  const std::vector<double> x = Points();
  const SolveRun run = SolveAt(model, Strategy(EllipticStrategyKind::kFine), x);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.result.cells, 256);
  const auto a = [&counted](double y) {
    return 2.0 + std::sin(2.0 * kPi * y / counted.eps);
  };
  const Direct direct = SolveDirectly(model, 256, a, x);
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_EQ(run.Values(k), direct.values[k]) << k;
    // The algebraic part of an available assessment is the bound of the
    // finest solve for this quantity.
    const SpatialAssessment& assessment = run.result.evidence[k].discretisation;
    if (assessment.available()) {
      EXPECT_EQ(Value(assessment.algebraic()), AlgebraicOf(direct, k, 1.0))
          << k;
    }
  }
  // Solution, mean, gradient and flux all have an available estimate on
  // this smooth problem with a non-constant source.
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_TRUE(run.result.evidence[k].discretisation.available()) << k;
    EXPECT_EQ(run.result.evidence[k].total,
              run.result.evidence[k].discretisation.estimate())
        << k;
    EXPECT_FALSE(run.result.evidence[k].decision.has_value()) << k;
  }
}

TEST(HomogenisedStrategy, IsTheSchemeOnTheEffectiveCoefficient) {
  Counted counted;
  const PeriodicDiffusionModel model = CountedModel(&counted);
  const std::vector<double> x = Points();
  const SolveRun run =
      SolveAt(model, Strategy(EllipticStrategyKind::kHomogenised), x);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  // a* is EffectiveCoefficient() over 64 nodes of [0, 0.25].
  double effective = 0.0;
  MultiscaleWork multiscale_work;
  ASSERT_TRUE(EffectiveCoefficient(
                  [&counted](double& y) {
                    return 2.0 + std::sin(2.0 * kPi * y / counted.eps);
                  },
                  *MakeUniformMesh(0.0, 0.25, 64, MeshBoundary::kPeriodic),
                  effective, multiscale_work)
                  .ok());
  EXPECT_EQ(run.result.effective_coefficient, effective);
  const Direct direct = SolveDirectly(
      model, 256, [effective](double /*y*/) { return effective; }, x);
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_EQ(run.Values(k), direct.values[k]) << k;
    const SpatialAssessment& assessment = run.result.evidence[k].discretisation;
    if (assessment.available()) {
      EXPECT_EQ(Value(assessment.algebraic()),
                AlgebraicOf(direct, k, effective))
          << k;
    }
  }
  // The model-error bounds: those of BoundPeriodicModelError() with the
  // hypotheses of the model, delta* of the strategy and the flux bound
  // Q = a* |3 - 1| / 2 + 3 * 2 / 2 = a* + 3 (the exact maximum of |q_0|
  // would be smaller; this Q is what the solver states), rounded upward:
  // at least the bounds with Q rounded to nearest, at most those with Q a
  // few units larger.
  PeriodicModelHypotheses h;
  h.lower = 0.0;
  h.upper = 2.0;
  h.period = 0.25;
  h.whole_periods = true;
  h.coefficient_min = 1.0;
  h.coefficient_max = 3.0;
  h.effective = effective;
  h.inverse_mean_error = 1e-14;
  h.source_max = 3.0;
  const auto bounds_with = [&h](double flux_max) {
    h.flux_max = flux_max;
    ModelErrorAssessment assessment;
    SpatialEstimateWork work;
    EXPECT_TRUE(BoundPeriodicModelError(h, assessment, work).ok());
    return assessment;
  };
  const ModelErrorAssessment lower = bounds_with(effective + 3.0);
  const ModelErrorAssessment upper =
      bounds_with((effective + 3.0) * (1.0 + 0x1p-48));
  EXPECT_TRUE(run.result.model_error.available());
  for (std::size_t k = 0; k < 4; ++k) {
    const auto quantity = static_cast<ModelQuantity>(k);
    const double bound = Value(run.result.evidence[k].model_bound);
    EXPECT_EQ(bound, Value(run.result.model_error.bound(quantity))) << k;
    EXPECT_GE(bound, Value(lower.bound(quantity))) << k;
    EXPECT_LE(bound, Value(upper.bound(quantity))) << k;
    const std::optional<double> estimate =
        run.result.evidence[k].discretisation.estimate();
    if (estimate.has_value()) {
      EXPECT_EQ(Value(run.result.evidence[k].total), NextUp(bound + *estimate))
          << k;
    } else {
      EXPECT_FALSE(run.result.evidence[k].total.has_value()) << k;
    }
  }
}

// The work of a solve on N, 2N and 4N cells with m points at no centre:
// per mesh of n cells, the solve evaluates the coefficient P n times and
// the source 2 P (n - 1) times and assembles n cells; the recovery of the
// gradient and the flux evaluates the source 2 P times and the coefficient
// once per point; the re-assembly repeats the solve's evaluations and
// cells. Every call of the model's functions is counted.
TEST(Work, IsCountedExactly) {
  const std::vector<double> x = Points();
  const auto m = static_cast<std::int64_t>(x.size());
  constexpr std::int64_t kP = kRulePoints;
  for (const auto kind :
       {EllipticStrategyKind::kFine, EllipticStrategyKind::kHomogenised}) {
    Counted counted;
    const PeriodicDiffusionModel model = CountedModel(&counted);
    const EllipticStrategy strategy = Strategy(kind);
    const SolveRun run = SolveAt(model, strategy, x);
    ASSERT_TRUE(run.status.ok());
    const std::int64_t n = strategy.coarse_cells;
    const std::int64_t cells = 7 * n;  // N + 2N + 4N
    const SpaceWork& space = run.result.space_work;
    EXPECT_EQ(space.elliptic_solves, 3);
    EXPECT_EQ(space.failed_elliptic_solves, 0);
    EXPECT_EQ(space.linear_solves, 3);
    EXPECT_EQ(space.linear_unknowns, cells - 3);
    EXPECT_EQ(space.cells_assembled, 2 * cells);
    EXPECT_EQ(space.coefficient_evaluations, (2 * kP * cells) + (3 * m));
    EXPECT_EQ(space.source_evaluations, (4 * kP * (cells - 3)) + (6 * kP * m));
    EXPECT_EQ(counted.source_calls, space.source_evaluations);
    const SpatialEstimateWork& estimate = run.result.estimate_work;
    EXPECT_EQ(estimate.residuals, static_cast<std::uint64_t>(cells - 3));
    EXPECT_EQ(estimate.algebraic_bounds, 3U);
    EXPECT_EQ(estimate.observations, 12U);
    EXPECT_EQ(estimate.observed_values,
              static_cast<std::uint64_t>(3 * ((3 * m) + 1)));
    std::uint64_t available = 0;
    for (const EllipticEvidence& evidence : run.result.evidence) {
      available += evidence.discretisation.available() ? 1U : 0U;
    }
    EXPECT_EQ(estimate.assessments, available);
    EXPECT_EQ(estimate.unavailable, 4U - available);
    const MultiscaleWork& multiscale = run.result.multiscale_work;
    EXPECT_EQ(multiscale.failed_effective_coefficients, 0);
    if (kind == EllipticStrategyKind::kFine) {
      EXPECT_EQ(estimate.model_error_bounds, 0U);
      EXPECT_EQ(multiscale.effective_coefficients, 0);
      EXPECT_EQ(multiscale.coefficient_evaluations, 0);
      EXPECT_EQ(counted.coefficient_calls, space.coefficient_evaluations);
    } else {
      EXPECT_EQ(estimate.model_error_bounds, 1U);
      EXPECT_EQ(multiscale.effective_coefficients, 1);
      EXPECT_EQ(multiscale.coefficient_evaluations, 64);
      // The solves use a*: the model's coefficient is called only for it.
      EXPECT_EQ(counted.coefficient_calls, 64);
    }
  }
}

TEST(FineStrategy, NeedsNoHomogenisedHypothesis) {
  Counted counted;
  PeriodicDiffusionModel model = CountedModel(&counted);
  model.coefficient_max = std::nan("");
  model.period = std::nan("");
  model.source_max = std::nan("");
  EllipticStrategy strategy = Strategy(EllipticStrategyKind::kFine);
  strategy.period_nodes = 0;
  strategy.inverse_mean_error = std::nan("");
  EXPECT_TRUE(SolveAt(model, strategy, Points()).status.ok());
}

// Every work counter of a solution, in the order of the members of
// SpaceWork, SpatialEstimateWork and MultiscaleWork.
using Counters = std::array<std::int64_t, 17>;
Counters CountersOf(const EllipticSolution& s) {
  const SpaceWork& w = s.space_work;
  const SpatialEstimateWork& e = s.estimate_work;
  const MultiscaleWork& m = s.multiscale_work;
  const auto u = [](std::uint64_t v) { return static_cast<std::int64_t>(v); };
  return {w.coefficient_evaluations,
          w.source_evaluations,
          w.cells_assembled,
          w.linear_solves,
          w.linear_unknowns,
          w.elliptic_solves,
          w.failed_elliptic_solves,
          u(e.observations),
          u(e.observed_values),
          u(e.assessments),
          u(e.unavailable),
          u(e.residuals),
          u(e.algebraic_bounds),
          u(e.model_error_bounds),
          m.coefficient_evaluations,
          m.effective_coefficients,
          m.failed_effective_coefficients};
}

// The increments of a call, given as the non-zero entries of the 17
// counters (index, increment).
Counters Increments(
    std::initializer_list<std::pair<std::size_t, std::int64_t>> entries) {
  Counters made{};
  for (const auto& [index, increment] : entries) {
    made.at(index) = increment;
  }
  return made;
}
// Indices into Counters.
constexpr std::size_t kCoefficientEvaluations = 0;
constexpr std::size_t kSourceEvaluations = 1;
constexpr std::size_t kCellsAssembled = 2;
constexpr std::size_t kLinearSolves = 3;
constexpr std::size_t kLinearUnknowns = 4;
constexpr std::size_t kEllipticSolves = 5;
constexpr std::size_t kFailedEllipticSolves = 6;
constexpr std::size_t kMultiscaleEvaluations = 14;
constexpr std::size_t kEffectiveCoefficients = 15;
constexpr std::size_t kFailedEffectiveCoefficients = 16;

// Every observable result of a solution, and the values of its views.
struct Snapshot {
  std::vector<double> views[3];
  // The result view descriptors of the solution: data address, memory
  // space, size, stride and span of each.
  struct Descriptor {
    const double* data = nullptr;
    MemorySpace space = MemorySpace::kHost;
    extent_t size = 0;
    stride_t stride = 0;
    index_t span = 0;
    bool operator==(const Descriptor&) const = default;
  };
  std::array<Descriptor, 3> descriptors;
  double mean = 0.0;
  std::int64_t cells = 0;
  double effective = 0.0;
  bool model_available = false;
  std::array<std::optional<double>, 4> model_bounds;
  struct Evidence {
    bool available = false;
    SpatialUnavailableReason reason = SpatialUnavailableReason::kNone;
    std::int64_t cells = 0;
    std::array<std::optional<double>, 5> numbers;
    std::optional<double> model_bound;
    std::optional<double> total;
    std::optional<TargetDecision> decision;
    bool operator==(const Evidence&) const = default;
  };
  std::array<Evidence, 4> evidence;
  Counters counters{};
};

Snapshot Take(const EllipticSolution& s, const std::vector<double>& solution,
              const std::vector<double>& gradient,
              const std::vector<double>& flux) {
  Snapshot made;
  made.views[0] = solution;
  made.views[1] = gradient;
  made.views[2] = flux;
  const std::array<const ArrayView<double, 1>*, 3> views = {
      &s.solution, &s.gradient, &s.flux};
  for (std::size_t i = 0; i < 3; ++i) {
    const ArrayView<double, 1>& v = *views[i];
    made.descriptors[i] = {v.data(), v.space(), v.size(), v.layout().stride(0),
                           v.layout().required_span()};
  }
  made.mean = s.mean;
  made.cells = s.cells;
  made.effective = s.effective_coefficient;
  made.model_available = s.model_error.available();
  for (std::size_t k = 0; k < 4; ++k) {
    made.model_bounds[k] = s.model_error.bound(static_cast<ModelQuantity>(k));
    const EllipticEvidence& e = s.evidence[k];
    const SpatialAssessment& d = e.discretisation;
    made.evidence[k] = {d.available(),
                        d.reason(),
                        d.cells(),
                        {d.estimate(), d.discretisation(), d.algebraic(),
                         d.difference(), d.observed_order()},
                        e.model_bound,
                        e.total,
                        e.decision};
  }
  made.counters = CountersOf(s);
  return made;
}

// Seeds every result and counter of a solution with non-default values,
// so that a call that clears or rewrites any of them is detected.
void Seed(EllipticSolution& s) {
  s.mean = 7.25;
  s.cells = 77;
  s.effective_coefficient = 7.5;
  s.model_error = ModelErrorAssessment::Available(1.5, 2.5, 3.5, 4.5);
  for (std::size_t k = 0; k < 4; ++k) {
    const double v = static_cast<double>(k);
    s.evidence[k] = {
        SpatialAssessment::Available(9, 2.0 + v, 1e-3, 2e-3, 3e-4, 4e-3 + v),
        5.5 + v, 6.5 + v, TargetDecision::kExceeded};
  }
  s.space_work = {11, 12, 13, 14, 15, 16, 17};
  s.estimate_work = {21, 22, 23, 24, 25, 26, 27};
  s.multiscale_work = {31, 32, 33};
}

// One call of Solve() on a seeded solution whose views hold 7.
struct SeededRun {
  std::vector<double> points;
  std::vector<double> solution;
  std::vector<double> gradient;
  std::vector<double> flux;
  EllipticSolution result;
  Snapshot before;
  Status status = Status::Ok();
};

std::unique_ptr<SeededRun> SolveSeeded(
    const PeriodicDiffusionModel& model, const EllipticStrategy& strategy,
    const std::vector<double>& points,
    const std::array<double, 4>& tolerances) {
  auto run = std::make_unique<SeededRun>();
  run->points = points;
  run->solution.assign(points.size(), 7.0);
  run->gradient.assign(points.size(), 7.0);
  run->flux.assign(points.size(), 7.0);
  EllipticContext context;
  context.points = ViewOf(run->points);
  context.tolerances = tolerances;
  run->result.solution = ViewOf(run->solution);
  run->result.gradient = ViewOf(run->gradient);
  run->result.flux = ViewOf(run->flux);
  Seed(run->result);
  run->before = Take(run->result, run->solution, run->gradient, run->flux);
  run->status = Solve(model, strategy, context, run->result);
  return run;
}

// Expects every result of `after` equal to `before`, and the counters
// increased by exactly `increments`.
void ExpectUnchanged(const Snapshot& before, const Snapshot& after,
                     const Counters& increments, const std::string& name) {
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_EQ(after.views[i], before.views[i]) << name << " view " << i;
    EXPECT_TRUE(after.descriptors[i] == before.descriptors[i])
        << name << " view descriptor " << i;
  }
  EXPECT_EQ(after.mean, before.mean) << name;
  EXPECT_EQ(after.cells, before.cells) << name;
  EXPECT_EQ(after.effective, before.effective) << name;
  EXPECT_EQ(after.model_available, before.model_available) << name;
  EXPECT_EQ(after.model_bounds, before.model_bounds) << name;
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_TRUE(after.evidence[k] == before.evidence[k])
        << name << " evidence " << k;
  }
  for (std::size_t i = 0; i < increments.size(); ++i) {
    EXPECT_EQ(after.counters[i] - before.counters[i], increments[i])
        << name << " counter " << i;
  }
}

void ExpectRefusedUnchanged(const SeededRun& run, const std::string& name) {
  ExpectUnchanged(run.before,
                  Take(run.result, run.solution, run.gradient, run.flux),
                  Counters{}, name);
}

struct Refusal {
  std::string name;
  EllipticStrategyKind kind;
  std::function<void(PeriodicDiffusionModel&, EllipticStrategy&,
                     std::array<double, 4>&)>
      change;
};

constexpr double kAbove = 0x1p501;   // above the numeric domain
constexpr double kBelow = 0x1p-501;  // a non-zero magnitude below it
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr auto kFine = EllipticStrategyKind::kFine;
constexpr auto kHomogenised = EllipticStrategyKind::kHomogenised;
using M = PeriodicDiffusionModel;
using S = EllipticStrategy;
using T = std::array<double, 4>;

// One refusal per check of the model, the strategy and the tolerances
// (kInvalidArgument), each before any work.
std::vector<Refusal> Refusals() {
  return {
      {"no coefficient", kFine, [](M& m, S&, T&) { m.coefficient = nullptr; }},
      {"no source", kFine, [](M& m, S&, T&) { m.source = nullptr; }},
      {"lower above the domain", kFine,
       [](M& m, S&, T&) { m.lower = -kAbove; }},
      {"lower below the domain", kFine, [](M& m, S&, T&) { m.lower = kBelow; }},
      {"upper not finite", kFine, [](M& m, S&, T&) { m.upper = kInf; }},
      {"upper at lower", kFine, [](M& m, S&, T&) { m.upper = m.lower; }},
      {"length above the domain", kFine,
       [](M& m, S&, T&) {
         m.lower = -0x1p500;
         m.upper = 0x1p500;
       }},
      {"left value above the domain", kFine,
       [](M& m, S&, T&) { m.left_value = kAbove; }},
      {"right value not a number", kFine,
       [](M& m, S&, T&) { m.right_value = kNan; }},
      {"least coefficient zero", kFine,
       [](M& m, S&, T&) { m.coefficient_min = 0.0; }},
      {"least coefficient below the domain", kFine,
       [](M& m, S&, T&) { m.coefficient_min = kBelow; }},
      {"largest coefficient below the least", kHomogenised,
       [](M& m, S&, T&) { m.coefficient_max = 0.5; }},
      {"largest coefficient above the domain", kHomogenised,
       [](M& m, S&, T&) { m.coefficient_max = kAbove; }},
      {"period zero", kHomogenised, [](M& m, S&, T&) { m.period = 0.0; }},
      {"period above the domain", kHomogenised,
       [](M& m, S&, T&) { m.period = kAbove; }},
      {"source bound negative", kHomogenised,
       [](M& m, S&, T&) { m.source_max = -1.0; }},
      {"source bound not a number", kHomogenised,
       [](M& m, S&, T&) { m.source_max = kNan; }},
      {"strategy kind", kFine,
       [](M&, S& s, T&) {
         // The refusal of a value outside the enumeration is what is tested.
         // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
         s.kind = static_cast<EllipticStrategyKind>(2);
       }},
      {"no coarse cell", kFine, [](M&, S& s, T&) { s.coarse_cells = 0; }},
      {"too many coarse cells", kFine,
       [](M&, S& s, T&) { s.coarse_cells = kMaxEllipticCoarseCells + 1; }},
      {"negative resolved cells", kFine,
       [](M&, S& s, T&) { s.resolved_cells = -1; }},
      {"no quadrature point", kFine,
       [](M&, S& s, T&) { s.quadrature_points = 0; }},
      {"too many quadrature points", kFine,
       [](M&, S& s, T&) { s.quadrature_points = kMaxQuadraturePoints + 1; }},
      {"order tolerance negative", kFine,
       [](M&, S& s, T&) { s.order_tolerance = -0.25; }},
      {"order tolerance above the domain", kFine,
       [](M&, S& s, T&) { s.order_tolerance = kAbove; }},
      {"difference floor not a number", kFine,
       [](M&, S& s, T&) { s.difference_floor = kNan; }},
      {"safety zero", kFine, [](M&, S& s, T&) { s.safety = 0.0; }},
      {"safety below the domain", kFine,
       [](M&, S& s, T&) { s.safety = kBelow; }},
      {"no period node", kHomogenised,
       [](M&, S& s, T&) { s.period_nodes = 0; }},
      {"too many period nodes", kHomogenised,
       [](M&, S& s, T&) { s.period_nodes = kMaxEllipticCoarseCells + 1; }},
      {"accuracy of a* not a number", kHomogenised,
       [](M&, S& s, T&) { s.inverse_mean_error = kNan; }},
      {"accuracy of a* negative", kHomogenised,
       [](M&, S& s, T&) { s.inverse_mean_error = -1e-14; }},
      {"tolerance zero", kFine, [](M&, S&, T& t) { t[0] = 0.0; }},
      {"tolerance not finite", kFine, [](M&, S&, T& t) { t[1] = kInf; }},
      {"tolerance below the domain", kHomogenised,
       [](M&, S&, T& t) { t[3] = kBelow; }},
  };
}

TEST(Refusals, OfTheModelStrategyAndToleranceChargeNothing) {
  for (const Refusal& refusal : Refusals()) {
    Counted counted;
    PeriodicDiffusionModel model = CountedModel(&counted);
    EllipticStrategy strategy = Strategy(refusal.kind);
    std::array<double, 4> tolerances = {kNan, kNan, kNan, kNan};
    refusal.change(model, strategy, tolerances);
    const auto run = SolveSeeded(model, strategy, Points(), tolerances);
    EXPECT_EQ(run->status.code(), ErrorCode::kInvalidArgument) << refusal.name;
    ExpectRefusedUnchanged(*run, refusal.name);
    EXPECT_EQ(counted.coefficient_calls + counted.source_calls, 0)
        << refusal.name;
  }
}

// The views of one call: `points` and the three result vectors of `m`
// values each (holding 7), or those a case substitutes.
struct Views {
  std::vector<double> points = Points();
  std::vector<double> solution = std::vector<double>(points.size(), 7.0);
  std::vector<double> gradient = std::vector<double>(points.size(), 7.0);
  std::vector<double> flux = std::vector<double>(points.size(), 7.0);

  // One point and one value per result.
  void MakeSingle() {
    points = {0.5};
    solution = {7.0};
    gradient = {7.0};
    flux = {7.0};
  }
};

// A view of one double of the solution object itself.
ArrayView<double, 1> ViewOfMember(double& member) {
  Result<ArrayView<double, 1>> view =
      MakeArrayView(View<double>(&member, 1, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

TEST(Refusals, OfTheViews) {
  Counted counted;
  const PeriodicDiffusionModel model = CountedModel(&counted);
  const EllipticStrategy strategy = Strategy(EllipticStrategyKind::kFine);
  struct Case {
    std::string name;
    ErrorCode code;
    std::function<void(Views&, EllipticContext&, EllipticSolution&)> change;
  };
  const auto rebind = [](Views& v, EllipticContext& c, EllipticSolution& s) {
    c.points = ViewOf(v.points);
    s.solution = ViewOf(v.solution);
    s.gradient = ViewOf(v.gradient);
    s.flux = ViewOf(v.flux);
  };
  const std::vector<Case> cases = {
      {"no point", ErrorCode::kShape,
       [&rebind](Views& v, EllipticContext& c, EllipticSolution& s) {
         v.points.clear();
         v.solution.clear();
         v.gradient.clear();
         v.flux.clear();
         rebind(v, c, s);
       }},
      {"result of another size", ErrorCode::kShape,
       [](Views& v, EllipticContext&, EllipticSolution& s) {
         v.gradient.push_back(7.0);
         s.gradient = ViewOf(v.gradient);
       }},
      {"points in device memory", ErrorCode::kMemoryAccess,
       [](Views& v, EllipticContext& c, EllipticSolution&) {
         c.points = ViewOf(v.points, MemorySpace::kDevice);
       }},
      {"result in device memory", ErrorCode::kMemoryAccess,
       [](Views& v, EllipticContext&, EllipticSolution& s) {
         s.flux = ViewOf(v.flux, MemorySpace::kDevice);
       }},
      {"results share memory", ErrorCode::kInvalidArgument,
       [](Views& v, EllipticContext&, EllipticSolution& s) {
         s.gradient = ViewOf(v.solution);
       }},
      {"points share memory with a result", ErrorCode::kInvalidArgument,
       [](Views& v, EllipticContext&, EllipticSolution& s) {
         s.flux = ViewOf(v.points);
       }},
      {"a result in the solution object", ErrorCode::kInvalidArgument,
       [&rebind](Views& v, EllipticContext& c, EllipticSolution& s) {
         v.MakeSingle();
         rebind(v, c, s);
         s.solution = ViewOfMember(s.mean);
       }},
      {"the points in the solution object", ErrorCode::kInvalidArgument,
       [&rebind](Views& v, EllipticContext& c, EllipticSolution& s) {
         v.MakeSingle();
         rebind(v, c, s);
         c.points = ViewOfMember(s.effective_coefficient);
       }},
  };
  for (const Case& c : cases) {
    Views views;
    EllipticContext context;
    EllipticSolution solution;
    rebind(views, context, solution);
    Seed(solution);
    c.change(views, context, solution);
    const std::vector<double> points = views.points;
    const Snapshot before =
        Take(solution, views.solution, views.gradient, views.flux);
    EXPECT_EQ(Solve(model, strategy, context, solution).code(), c.code)
        << c.name;
    EXPECT_EQ(views.points, points) << c.name;
    ExpectUnchanged(before,
                    Take(solution, views.solution, views.gradient, views.flux),
                    Counters{}, c.name);
    EXPECT_EQ(counted.coefficient_calls + counted.source_calls, 0) << c.name;
  }
}

// The work of each failure after the checks, from the documented work of
// the kernels (P = 4 rule points, N = 64 coarse cells, 11 points):
TEST(Failures, AfterTheChecksLeaveTheResultsAndCountTheWork) {
  const std::array<double, 4> none = {kNan, kNan, kNan, kNan};
  {
    // A point outside the domain (the last of 11): the first solve on 64
    // cells is done (4 * 64 coefficient and 2 * 4 * 63 source evaluations,
    // 64 cells, 63 unknowns), the 10 points before it are recovered (one
    // coefficient and 2 * 4 source evaluations each) and the recovery of
    // the solution at 2.5 ends with kIndex before any evaluation.
    Counted counted;
    std::vector<double> x = Points();
    x.back() = 2.5;
    const auto run = SolveSeeded(
        CountedModel(&counted), Strategy(EllipticStrategyKind::kFine), x, none);
    EXPECT_EQ(run->status.code(), ErrorCode::kIndex);
    const Counters expected = Increments({{kCoefficientEvaluations, 266},
                                          {kSourceEvaluations, 584},
                                          {kCellsAssembled, 64},
                                          {kLinearSolves, 1},
                                          {kLinearUnknowns, 63},
                                          {kEllipticSolves, 1}});
    ExpectUnchanged(run->before,
                    Take(run->result, run->solution, run->gradient, run->flux),
                    expected, "point outside");
    EXPECT_EQ(counted.coefficient_calls, 266);
    EXPECT_EQ(counted.source_calls, 584);
  }
  {
    // A coefficient that is not positive (a = sin(8 pi x) - 0.5, negative
    // at the first rule point of cell 0): the first solve evaluates the
    // 4 rule points of cell 0 and fails before any load.
    Counted counted;
    counted.offset = -2.5;
    const auto run =
        SolveSeeded(CountedModel(&counted),
                    Strategy(EllipticStrategyKind::kFine), Points(), none);
    EXPECT_EQ(run->status.code(), ErrorCode::kNumerical);
    const Counters expected = Increments({{kCoefficientEvaluations, 4},
                                          {kCellsAssembled, 1},
                                          {kEllipticSolves, 1},
                                          {kFailedEllipticSolves, 1}});
    ExpectUnchanged(run->before,
                    Take(run->result, run->solution, run->gradient, run->flux),
                    expected, "fine coefficient not positive");
    EXPECT_EQ(counted.coefficient_calls, 4);
    EXPECT_EQ(counted.source_calls, 0);
  }
  {
    // The same coefficient for the effective coefficient: negative at the
    // first node, so EffectiveCoefficient() stops after one evaluation.
    Counted counted;
    counted.offset = -2.5;
    const auto run = SolveSeeded(CountedModel(&counted),
                                 Strategy(EllipticStrategyKind::kHomogenised),
                                 Points(), none);
    EXPECT_EQ(run->status.code(), ErrorCode::kNumerical);
    const Counters expected = Increments({{kMultiscaleEvaluations, 1},
                                          {kEffectiveCoefficients, 1},
                                          {kFailedEffectiveCoefficients, 1}});
    ExpectUnchanged(run->before,
                    Take(run->result, run->solution, run->gradient, run->flux),
                    expected, "effective coefficient not positive");
    EXPECT_EQ(counted.coefficient_calls, 1);
    EXPECT_EQ(counted.source_calls, 0);
  }
  {
    // a* = sqrt(3) above the stated largest coefficient 1.5: the
    // hypotheses are inconsistent once a* is computed from 64 nodes; no
    // bound and no solve.
    Counted counted;
    PeriodicDiffusionModel model = CountedModel(&counted);
    model.coefficient_max = 1.5;
    const auto run = SolveSeeded(
        model, Strategy(EllipticStrategyKind::kHomogenised), Points(), none);
    EXPECT_EQ(run->status.code(), ErrorCode::kInvalidArgument);
    const Counters expected =
        Increments({{kMultiscaleEvaluations, 64}, {kEffectiveCoefficients, 1}});
    ExpectUnchanged(run->before,
                    Take(run->result, run->solution, run->gradient, run->flux),
                    expected, "a* outside the bounds");
    EXPECT_EQ(counted.coefficient_calls, 64);
    EXPECT_EQ(counted.source_calls, 0);
  }
}

}  // namespace
}  // namespace imce
