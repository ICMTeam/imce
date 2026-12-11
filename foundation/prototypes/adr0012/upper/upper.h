// SPDX-License-Identifier: Apache-2.0
// ADR 0012 conformance prototype: code that stands for a layer above
// foundation (kernels). It uses only the portable interface of
// imce/adr0012/exec.h: no vendor header, vendor call or launch syntax.
#ifndef IMCE_ADR0012_UPPER_H_
#define IMCE_ADR0012_UPPER_H_

#include "imce/adr0012/exec.h"

namespace imce::adr0012::upper {

// Prototype A: out[i] = (u[i + 1] - u[i]) / h through the fixed primitive
// LinearCombination; out.size + 1 == u.size. Executes in out's space.
Status ForwardDifference(View u, double h, View out);

// Prototype B: linear interpolation of the periodic grid function u
// (x_j = j, period u.size) at the departure points x_i - shift[i], through
// ParallelFor in the given space.
Status PeriodicGather(Space space, View u, View shift, View out);

}  // namespace imce::adr0012::upper

#endif  // IMCE_ADR0012_UPPER_H_
