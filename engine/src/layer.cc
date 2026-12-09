// SPDX-License-Identifier: Apache-2.0

#include "imce/engine/layer.h"

#include "imce/solvers/layer.h"

namespace imce {

int EngineLayerIndex() noexcept { return SolversLayerIndex() + 1; }

}  // namespace imce
