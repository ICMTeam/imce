// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.no_exceptions: the
// public headers of kernels.algebra, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const MatrixView& a,
                                          const VectorView& b,
                                          const VectorView& x) {
  AlgebraWork work;
  if (!SolveDense(a, b, work).ok()) {
    return Status(ErrorCode::kInternal, "dense");
  }
  Result<NewtonWorkspace> workspace = CreateNewtonWorkspace(x.size(), 8);
  if (!workspace.ok()) {
    return workspace.status();
  }
  NewtonReport report;
  return SolveNewton(
      [](const VectorView& v, const VectorView& f) {
        f(0) = (v(0) * v(0)) - 2.0;
        return Status::Ok();
      },
      [](const VectorView& v, const MatrixView& j) {
        j(0, 0) = 2.0 * v(0);
        return Status::Ok();
      },
      x, NewtonOptions(), *workspace, report, work);
}

}  // namespace
}  // namespace imce
