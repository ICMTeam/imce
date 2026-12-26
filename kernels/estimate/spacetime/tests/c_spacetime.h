// SPDX-License-Identifier: Apache-2.0
// Benchmark C for the tests of kernels.estimate.spacetime: the problem
// u_t - (a u_x)_x = -u/delta + f on [0, 1], u = 0 at both ends,
// u(0, x) = 2 g(x), a = 2 + sin(2 pi x / eps),
// g = sin(pi x) + eps sin(2 pi x / eps), b = 1 + exp(-t/delta),
// f = g/delta - b (a' g' + a g''), whose solution is u = b g
// (docs/mathematics/benchmarks.md, section C; benchmarks/references/C).
// It is discretised by the conservative scheme of kernels.space
// (kernels.space.semidiscrete: the operator D on the interior nodes and the
// control-volume averages G0 of g and G1 of a' g' + a g'') and integrated
// by kernels.time.semidiscrete with the reaction in the implicit operator,
// A = D + I/delta, and no explicit term:
//   u' = -A u + G0/delta - b(t) G1.
// The quantity of interest is u(T, x) at the interior observation points
// x = j/128 of expected.json (j = 1..127, nodes of every mesh used); its
// algebraic bound is the residual sum the integration records
// (CLM-SEMIDISCRETE-ALGEBRA: without an explicit term two integrations
// differ at the end by at most the sum of their residual sums, apart from
// rounding). True errors come from the closed form u = b g, which the
// reference test checks against the frozen values of expected.json.
#ifndef IMCE_KERNELS_ESTIMATE_SPACETIME_TESTS_C_SPACETIME_H_
#define IMCE_KERNELS_ESTIMATE_SPACETIME_TESTS_C_SPACETIME_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/spacetime.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/semidiscrete.h"
#include "imce/kernels/space/work.h"
#include "imce/kernels/time/imex.h"

namespace imce::spacetime_test {

// The observation points x = j / 128 (expected.json).
inline constexpr extent_t kObservationIntervals = 128;
// The observed values: the interior points.
inline constexpr extent_t kObservedValues = kObservationIntervals - 1;

inline ArrayView<double, 1> ViewOf(std::vector<double>& memory) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, MemorySpace::kHost);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

inline double Coefficient(double eps, double x) {
  return 2.0 + std::sin(2.0 * std::numbers::pi * x / eps);
}

inline double G(double eps, double x) {
  return std::sin(std::numbers::pi * x) +
         (eps * std::sin(2.0 * std::numbers::pi * x / eps));
}

// a' g' + a g'' = (a g')', written out.
inline double Flux(double eps, double x) {
  const double pi = std::numbers::pi;
  const double w = 2.0 * pi / eps;
  const double a = 2.0 + std::sin(w * x);
  const double a1 = w * std::cos(w * x);
  const double g1 = (pi * std::cos(pi * x)) + (eps * w * std::cos(w * x));
  const double g2 =
      (-pi * pi * std::sin(pi * x)) - (eps * w * w * std::sin(w * x));
  return (a1 * g1) + (a * g2);
}

// The exact solution u = (1 + exp(-t/delta)) g(x).
inline double Exact(double eps, double delta, double t, double x) {
  return (1.0 + std::exp(-t / delta)) * G(eps, x);
}

// The semidiscrete system on `cells` cells.
struct System {
  std::vector<double> diagonal;  // of D + I / delta
  std::vector<double> off;       // of D
  std::vector<double> g0;        // averages of g
  std::vector<double> g1;        // averages of a' g' + a g''
  std::vector<double> initial;   // 2 g at the interior nodes
};

inline System MakeSystem(double eps, double delta, extent_t cells) {
  const auto n = static_cast<std::size_t>(cells - 1);
  System s{std::vector<double>(n), std::vector<double>(n - 1),
           std::vector<double>(n), std::vector<double>(n),
           std::vector<double>(n)};
  const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells);
  EXPECT_TRUE(mesh.ok());
  SpaceWork work;
  const EllipticOptions options;
  EXPECT_TRUE(AssembleDiffusionOperator(
                  *mesh, [eps](double& x) { return Coefficient(eps, x); },
                  options, ViewOf(s.diagonal), ViewOf(s.off), work)
                  .ok());
  EXPECT_TRUE(AssembleControlVolumeAverages(
                  *mesh, [eps](double& x) { return G(eps, x); }, options,
                  ViewOf(s.g0), work)
                  .ok());
  EXPECT_TRUE(AssembleControlVolumeAverages(
                  *mesh, [eps](double& x) { return Flux(eps, x); }, options,
                  ViewOf(s.g1), work)
                  .ok());
  for (std::size_t j = 0; j < n; ++j) {
    s.diagonal[j] += 1.0 / delta;
    s.initial[j] = 2.0 * G(eps, mesh->Node(static_cast<index_t>(j) + 1));
  }
  return s;
}

// One case: the problem (eps, delta), the method, the observation time T
// and the stage solves.
struct Case {
  double epsilon = 0.0;
  double delta = 0.0;
  ImexMethod method = ImexMethod::kImexEuler;
  double time = 0.0;
  StageSolveOptions solve;
};

// The observation operator of a case: integrates on (cells, steps) to T and
// observes u at x = j / 128; the algebraic bound is the recorded residual
// sum. Cells must be multiples of 128. Systems are assembled once per mesh.
class Observer {
 public:
  explicit Observer(const Case& c) : case_(c) {}

  Status operator()(std::int64_t cells, std::int64_t steps,
                    const ObservationView& out, double& algebraic) noexcept {
    ++solves_;
    if (cells % kObservationIntervals != 0) {
      return Status(ErrorCode::kInvalidArgument, "cells not a multiple of 128");
    }
    auto found = systems_.find(cells);
    if (found == systems_.end()) {
      found =
          systems_.emplace(cells, MakeSystem(case_.epsilon, case_.delta, cells))
              .first;
    }
    System& s = found->second;
    std::vector<double> u = s.initial;
    const auto n = static_cast<extent_t>(u.size());
    std::vector<double> scratch(
        static_cast<std::size_t>(kImexScratchVectors * n));
    const SymmetricTridiagonalView op{ViewOf(s.diagonal), ViewOf(s.off)};
    const double delta = case_.delta;
    const auto source = [&s, delta](double t,
                                    const ArrayView<double, 1>& g) noexcept {
      const double b = 1.0 + std::exp(-t / delta);
      for (index_t j = 0; j < g.size(); ++j) {
        const auto k = static_cast<std::size_t>(j);
        g(j) = (s.g0[k] / delta) - (b * s.g1[k]);
      }
      return Status::Ok();
    };
    ImexWork work;
    Status status = IntegrateImex(case_.method, op, source, NoExplicitTerm{},
                                  0.0, case_.time, steps, case_.solve,
                                  ViewOf(u), ViewOf(scratch), work);
    if (!status.ok()) {
      return status;
    }
    const extent_t stride = cells / kObservationIntervals;
    for (extent_t j = 1; j < kObservationIntervals; ++j) {
      out(j - 1) = u[static_cast<std::size_t>((j * stride) - 1)];
    }
    algebraic = work.residual_sum;
    return Status::Ok();
  }

  // The largest |O - u(T, x_j)| of an observation.
  [[nodiscard]] double TrueError(const ObservationView& observed) const {
    double error = 0.0;
    for (extent_t j = 1; j < kObservationIntervals; ++j) {
      const double x =
          static_cast<double>(j) / static_cast<double>(kObservationIntervals);
      error = std::fmax(
          error, std::fabs(observed(j - 1) -
                           Exact(case_.epsilon, case_.delta, case_.time, x)));
    }
    return error;
  }

  [[nodiscard]] std::int64_t solves() const { return solves_; }

 private:
  Case case_;
  std::map<std::int64_t, System> systems_;
  std::int64_t solves_ = 0;
};

}  // namespace imce::spacetime_test

#endif  // IMCE_KERNELS_ESTIMATE_SPACETIME_TESTS_C_SPACETIME_H_
