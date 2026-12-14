// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.mesh.no_exceptions: the
// public headers of kernels.mesh, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation umbrella
// provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ArrayView<double, 1>& nodes,
                                          const ArrayView<double, 1>& centres) {
  Result<UniformMesh> mesh =
      MakeUniformMesh(0.0, 1.0, centres.size(), MeshBoundary::kPeriodic);
  if (!mesh.ok()) {
    return mesh.status();
  }
  Result<index_t> cell = mesh->Cell(-1);
  Result<index_t> located = mesh->Locate(0.3);
  if (!cell.ok() || !located.ok() || mesh->Node(0) != mesh->Centre(0)) {
    return Status(ErrorCode::kInternal, "mesh");
  }
  if (Status filled = FillNodes(*mesh, nodes); !filled.ok()) {
    return filled;
  }
  return FillCentres(*mesh, centres);
}

}  // namespace
}  // namespace imce
