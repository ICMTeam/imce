// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.multiscale.no_exceptions:
// the public headers of kernels.multiscale, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). The
// foundation umbrella provides the foundation types the call uses.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(extent_t nodes, double& effective) {
  Result<UniformMesh> period =
      MakeUniformMesh(0.0, 1.0, nodes, MeshBoundary::kPeriodic);
  if (!period.ok()) {
    return period.status();
  }
  const auto a = [](double& y) { return 2.0 + y; };
  MultiscaleWork work;
  return EffectiveCoefficient(a, *period, effective, work);
}

}  // namespace
}  // namespace imce
