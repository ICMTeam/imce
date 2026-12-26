// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.solvers.elliptic.no_exceptions: the
// public headers of solvers.elliptic, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the types the calls use.
#include "imce/foundation.h"
#include "imce/solvers.h"

namespace imce {
namespace {

double One(const void* /*data*/, double /*x*/) noexcept { return 1.0; }

[[maybe_unused]] Status UsesEveryFunction() {
  double memory[4] = {0.5, 0.0, 0.0, 0.0};
  ArrayView<double, 1> views[4];
  for (int i = 0; i < 4; ++i) {
    Result<ArrayView<double, 1>> view =
        MakeArrayView(View<double>(memory + i, 1, MemorySpace::kHost),
                      *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
    if (!view.ok()) {
      return view.status();
    }
    views[i] = *view;
  }
  PeriodicDiffusionModel model;
  model.coefficient = &One;
  model.source = &One;
  model.coefficient_min = 1.0;
  EllipticStrategy strategy;
  strategy.coarse_cells = 4;
  EllipticContext context;
  context.points = views[0];
  EllipticSolution solution;
  solution.solution = views[1];
  solution.gradient = views[2];
  solution.flux = views[3];
  return Solve(model, strategy, context, solution);
}

}  // namespace
}  // namespace imce
