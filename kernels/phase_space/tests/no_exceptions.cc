// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.phase_space.no_exceptions:
// the public header of kernels.phase_space, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). The
// foundation umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(View<double> f, View<double> g,
                                          View<double> w, View<double> rho) {
  for (const TransportScheme scheme :
       {TransportScheme::kUpwind, TransportScheme::kLaxWendroff}) {
    if (const Launched step =
            TransportStep(MemorySpace::kHost, scheme, 0.5, f, g);
        !step.ok()) {
      return step.status();
    }
  }
  if (const Launched density = Density(MemorySpace::kHost, f, w, rho);
      !density.ok()) {
    return density.status();
  }
  Result<double> moment = MidpointMoment(MemorySpace::kHost, 1.0, rho, rho);
  return moment.ok() ? Status::Ok() : moment.status();
}

}  // namespace
}  // namespace imce
