// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.linalg.no_exceptions: the
// public headers of foundation.linalg, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8).
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const VectorView& x,
                                          const VectorView& y,
                                          const VectorView& z,
                                          const VectorView& w) {
  if (!Axpy(2.0, x, y).ok() || !Scal(2.0, x).ok() || !Copy(x, y).ok() ||
      !Swap(x, y).ok()) {
    return Status(ErrorCode::kInternal, "update");
  }
  if (!Dot(x, y).ok() || !Asum(x).ok() || !Nrm2(x).ok() || !Iamax(x).ok()) {
    return Status(ErrorCode::kInternal, "reduction");
  }
  return SolveTridiagonal(x, y, x, z, w);
}

}  // namespace
}  // namespace imce
