// SPDX-License-Identifier: Apache-2.0
// Consumer of the foundation layer alone: it includes only the layer's umbrella
// header and links only IMCE::foundation (consumer/CMakeLists.txt).

#include "imce/foundation.h"

int main() {
  // Expected: foundation is layer 0 in foundation < kernels < solvers < engine
  // (docs/OS.md, binding rule 6).
  return imce::FoundationLayerIndex() == 0 ? 0 : 1;
}
