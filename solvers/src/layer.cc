// SPDX-License-Identifier: Apache-2.0

#include "imce/solvers/layer.h"

#include "imce/kernels/layer.h"

namespace imce {

int SolversLayerIndex() noexcept { return KernelsLayerIndex() + 1; }

}  // namespace imce
