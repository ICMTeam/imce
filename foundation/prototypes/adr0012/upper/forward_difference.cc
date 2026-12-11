// SPDX-License-Identifier: Apache-2.0
// Prototype A: an upper-layer algorithm expressed with a fixed primitive.
#include "imce/adr0012/exec.h"
#include "upper.h"

namespace imce::adr0012::upper {

Status ForwardDifference(View u, double h, View out) {
  if (u.size == 0 || out.size + 1 != u.size) {
    return Status::kSizeMismatch;
  }
  return LinearCombination(1.0 / h, u.Sub(1, out.size), -1.0 / h,
                           u.Sub(0, out.size), out);
}

}  // namespace imce::adr0012::upper
