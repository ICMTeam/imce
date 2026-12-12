// SPDX-License-Identifier: Apache-2.0
// Consumer of the solvers layer alone: it includes only the layer's umbrella
// header and links only IMCE::solvers (consumer/CMakeLists.txt).

#include "imce/solvers.h"

int main() {
  // Expected: solvers is layer 2 in foundation < kernels < solvers < engine
  // (docs/OS.md, binding rule 6).
  return imce::SolversLayerIndex() == 2 ? 0 : 1;
}
