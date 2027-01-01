// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.observe.no_exceptions: the
// public headers of kernels.observe, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  double memory[8] = {0.0, 1.0, 0.0, 2.0, 0.5, 0.0, 0.0, 0.0};
  Result<ArrayView<double, 1>> times =
      MakeArrayView(View<double>(memory, 2, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{2}), LayoutLeft{}));
  Result<ArrayView<double, 2>> levels = MakeArrayView(
      View<double>(memory + 2, 2, MemorySpace::kHost),
      *MakeLayout(*MakeExtents(extent_t{2}, extent_t{1}), LayoutRight{}));
  Result<ArrayView<double, 1>> at =
      MakeArrayView(View<double>(memory + 4, 1, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
  Result<ArrayView<double, 1>> out =
      MakeArrayView(View<double>(memory + 5, 1, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(extent_t{1}), LayoutLeft{}));
  if (!times.ok() || !levels.ok() || !at.ok() || !out.ok()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  ObserveWork work;
  Status status = SampleLinear(*times, *levels, 0, *at, *out, work);
  if (!status.ok()) {
    return status;
  }
  double norm = 0.0;
  status = VectorNorm(NormKind::kTwo, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  status = DistanceNorm(NormKind::kMax, *times, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, 2);
  if (!mesh.ok()) {
    return mesh.status();
  }
  status = MeshNorm(NormKind::kOne, *mesh, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  status = MeshIntegral(*mesh, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, 2);
  if (!axis.ok()) {
    return axis.status();
  }
  status = MeshNorm(NormKind::kOne, *axis, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  status = MeshIntegral(*axis, *times, norm, work);
  if (!status.ok()) {
    return status;
  }
  if (work.calls != 7 || work.samples != 1 || work.failed_calls != 0) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
