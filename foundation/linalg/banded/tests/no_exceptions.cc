// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.linalg.banded.no_exceptions: the public headers of
// foundation/linalg/banded, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8).
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const VectorView& x,
                                          const VectorView& y,
                                          const VectorView& z,
                                          const VectorView& w) {
  if (!SolveBanded(0, 0, x, z, w).ok() ||
      !SolveBlockTridiagonal(1, x, y, x, z, w).ok() ||
      !SolveCyclicTridiagonal(x, y, x, z, w).ok()) {
    return Status(ErrorCode::kInternal, "solve");
  }
  return SolveTridiagonalBatched(1, x, y, x, z, w);
}

}  // namespace
}  // namespace imce
