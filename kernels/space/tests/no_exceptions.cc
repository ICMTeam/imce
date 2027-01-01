// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.space.no_exceptions: the
// public headers of kernels.space, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ArrayView<double, 1>& u,
                                          const ArrayView<double, 1>& q,
                                          const ArrayView<double, 1>& s) {
  Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, q.size());
  if (!mesh.ok()) {
    return mesh.status();
  }
  const auto a = [](double& x) { return 2.0 + x; };
  const auto f = [](double&) { return 1.0; };
  SpaceWork work;
  const EllipticOptions options;
  if (Status solved =
          SolveElliptic(*mesh, a, f, 0.0, 0.0, options, u, q, s, work);
      !solved.ok()) {
    return solved;
  }
  double value = 0.0;
  if (Status flux = RecoverFlux(*mesh, q, f, options, 0.5, value, work);
      !flux.ok()) {
    return flux;
  }
  if (Status gradient =
          RecoverGradient(*mesh, q, a, f, options, 0.5, value, work);
      !gradient.ok()) {
    return gradient;
  }
  if (Status solution = RecoverSolution(*mesh, u, 0.5, value);
      !solution.ok()) {
    return solution;
  }
  Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, q.size());
  if (!axis.ok()) {
    return axis.status();
  }
  if (Status solved =
          SolveElliptic(*axis, a, f, 0.0, 0.0, options, u, q, s, work);
      !solved.ok()) {
    return solved;
  }
  if (Status flux = RecoverFlux(*axis, q, f, options, 0.5, value, work);
      !flux.ok()) {
    return flux;
  }
  if (Status gradient =
          RecoverGradient(*axis, q, a, f, options, 0.5, value, work);
      !gradient.ok()) {
    return gradient;
  }
  return RecoverSolution(*axis, u, 0.5, value);
}

}  // namespace
}  // namespace imce
