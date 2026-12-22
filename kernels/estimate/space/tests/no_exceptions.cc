// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.estimate.space.no_exceptions:
// the public headers of kernels.estimate.space, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). The
// foundation umbrella provides the foundation types the calls use.
#include <cstdint>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ArrayView<double, 1>& k,
                                          const ArrayView<double, 1>& f,
                                          const ArrayView<double, 1>& u) {
  Result<MeshDoublingWorkspace> workspace = CreateMeshDoublingWorkspace(1);
  if (!workspace.ok()) {
    return workspace.status();
  }
  auto observe = [](std::int64_t cells, const ObservationView& out,
                    double& algebraic) noexcept {
    out(0) = 1.0 / static_cast<double>(cells * cells);
    algebraic = 0.0;
    return Status::Ok();
  };
  SpatialEstimateWork work;
  MeshDoublingRequest request;
  request.order = 2;
  request.coarse_cells = 4;
  SpatialAssessment assessment;
  if (Status status =
          EstimateMeshDoubling(request, observe, *workspace, assessment, work);
      !status.ok()) {
    return status;
  }
  MeshControlRequest control;
  control.estimate = request;
  control.tolerance = 1e-3;
  control.max_cells = 64;
  MeshControlResult result;
  if (Status status =
          ControlMeshDoubling(control, observe, *workspace, result, work);
      !status.ok()) {
    return status;
  }
  TridiagonalAlgebraicBound bound;
  if (Status status = BoundTridiagonalAlgebraicError(k, f, u, bound, work);
      !status.ok()) {
    return status;
  }
  PeriodicModelHypotheses hypotheses;
  ModelErrorAssessment model;
  if (Status status = BoundPeriodicModelError(hypotheses, model, work);
      !status.ok()) {
    return status;
  }
  const Result<TargetDecision> fine = DecideTarget(assessment, 1e-3);
  if (!fine.ok()) {
    return fine.status();
  }
  return DecideCoarseTarget(model, ModelQuantity::kMean, assessment, 1e-3)
      .status();
}

}  // namespace
}  // namespace imce
