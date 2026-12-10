// SPDX-License-Identifier: Apache-2.0

#include "imce/kernels/layer.h"

#include "imce/foundation/layer.h"

namespace imce {

int KernelsLayerIndex() noexcept { return FoundationLayerIndex() + 1; }

}  // namespace imce
