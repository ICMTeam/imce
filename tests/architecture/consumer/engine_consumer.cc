// SPDX-License-Identifier: Apache-2.0
// Consumer of the engine layer alone: it includes only the layer's umbrella
// header and links only IMCE::engine (consumer/CMakeLists.txt).

#include "imce/engine.h"

int main() {
  // Expected: engine is layer 3 in foundation < kernels < solvers < engine
  // (docs/OS.md, binding rule 6).
  return imce::EngineLayerIndex() == 3 ? 0 : 1;
}
