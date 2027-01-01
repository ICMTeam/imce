// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.space.semidiscrete.
// no_exceptions: the public header of kernels.space.semidiscrete, through the
// layer's umbrella header, must compile without exceptions (CODING_STANDARD
// 3.8). The foundation umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ArrayView<double, 1>& d,
                                          const ArrayView<double, 1>& o,
                                          const ArrayView<double, 1>& s) {
  Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, d.size() + 1);
  if (!mesh.ok()) {
    return mesh.status();
  }
  const auto a = [](double& x) { return 2.0 + x; };
  const auto f = [](double& x) { return x; };
  SpaceWork work;
  const EllipticOptions options;
  if (Status assembled =
          AssembleDiffusionOperator(*mesh, a, options, d, o, work);
      !assembled.ok()) {
    return assembled;
  }
  if (Status averaged =
          AssembleControlVolumeAverages(*mesh, f, options, s, work);
      !averaged.ok()) {
    return averaged;
  }
  Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, d.size() + 1);
  if (!axis.ok()) {
    return axis.status();
  }
  if (Status assembled =
          AssembleDiffusionOperator(*axis, a, options, d, o, work);
      !assembled.ok()) {
    return assembled;
  }
  return AssembleControlVolumeAverages(*axis, f, options, s, work);
}

}  // namespace
}  // namespace imce
