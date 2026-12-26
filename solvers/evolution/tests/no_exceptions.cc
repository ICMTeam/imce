// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.solvers.evolution.no_exceptions: the
// public headers of solvers.evolution, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the types the calls use.
#include "imce/foundation.h"
#include "imce/solvers.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  double memory[3] = {0.0, 0.0, 0.0};
  Result<ArrayView<double, 1>> view =
      MakeArrayView(View<double>(memory, 3, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{3}), LayoutLeft{}));
  if (!view.ok()) {
    return view.status();
  }
  memory[0] = ReactionDiffusionCoefficient(0.25, 0.5) +
              ReactionDiffusionProfile(0.25, 0.5) +
              ReactionDiffusionFluxDerivative(0.25, 0.5) +
              ReactionDiffusionSource(0.25, 0.1, 0.0, 0.5);
  EvolutionRequest request;
  request.cells = 4;
  request.steps = 1;
  EvolutionWork work;
  return SolveReactionDiffusion(request, *view, work);
}

}  // namespace
}  // namespace imce
