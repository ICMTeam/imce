// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.quadrature.no_exceptions:
// the public headers of kernels.quadrature, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). The
// foundation umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(double& integral) {
  Result<QuadratureRule> gauss = MakeGaussLegendreRule(4);
  if (!gauss.ok()) {
    return gauss.status();
  }
  QuadratureWork work;
  const auto f = [](double x) { return x * x; };
  for (const QuadratureRule& rule :
       {MidpointRule(), TrapezoidalRule(), SimpsonRule(), *gauss}) {
    if (Status status = IntegrateInterval(f, 0.0, 1.0, 4, rule, integral, work);
        !status.ok()) {
      return status;
    }
  }
  return IntegratePeriodic(f, 0.0, 1.0, 8, integral, work);
}

}  // namespace
}  // namespace imce
