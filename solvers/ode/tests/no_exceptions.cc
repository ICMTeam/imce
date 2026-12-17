// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.solvers.ode.no_exceptions: the
// public headers of solvers.ode, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// and kernels umbrellas provide the types the calls use.
#include <cstdint>
#include <span>

#include "imce/foundation.h"
#include "imce/kernels.h"
#include "imce/solvers.h"

namespace imce {
namespace {

void Ignore(void* /*data*/, std::int64_t /*level*/, double /*time*/,
            std::span<const double> /*state*/) noexcept {}

[[maybe_unused]] Status UsesEveryFunction() {
  double memory[2] = {0.5, 0.0};
  Result<ArrayView<double, 1>> at =
      MakeArrayView(View<double>(memory, 1, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
  Result<ArrayView<double, 1>> out =
      MakeArrayView(View<double>(memory + 1, 1, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
  if (!at.ok() || !out.ok()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  RelaxationModel model;
  model.epsilon = 0.1;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kBackwardEuler;
  strategy.steps = 10;
  OdeContext context;
  context.sample_times = *at;
  context.observer = OdeStepObserver{&Ignore, nullptr};
  OdeSolution solution;
  solution.samples = *out;
  return Solve(model, strategy, context, solution);
}

}  // namespace
}  // namespace imce
