// SPDX-License-Identifier: Apache-2.0
// Consumer of the kernels layer alone: it includes only the layer's umbrella
// header and links only IMCE::kernels (consumer/CMakeLists.txt).

#include "imce/kernels.h"

int main() {
  // Expected: kernels is layer 1 in foundation < kernels < solvers < engine
  // (docs/OS.md, binding rule 6).
  return imce::KernelsLayerIndex() == 1 ? 0 : 1;
}
