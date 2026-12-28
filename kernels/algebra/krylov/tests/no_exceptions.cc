// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.krylov.
// no_exceptions: the public header of the Krylov solvers, through the
// layer's umbrella header, must compile without exceptions
// (CODING_STANDARD 3.8), with SolveKrylov() instantiated for float and
// double (every method is reached from it).
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the explicit instantiations below then have external
// linkage, which no compiler reports as unused.
namespace imce::internal_krylov_no_exceptions {

template <OperatorScalar T>
Status UsesEveryFunction(const LinearOperator<T>& a,
                         const ReadOnlyArrayView<T, 1>& b,
                         const ArrayView<T, 1>& x) {
  KrylovOptions<T> options;
  KrylovReport report;
  return SolveKrylov<T>(a, b, x, options, report);
}

template Status UsesEveryFunction<float>(const LinearOperator<float>&,
                                         const ReadOnlyArrayView<float, 1>&,
                                         const ArrayView<float, 1>&);
template Status UsesEveryFunction<double>(const LinearOperator<double>&,
                                          const ReadOnlyArrayView<double, 1>&,
                                          const ArrayView<double, 1>&);

}  // namespace imce::internal_krylov_no_exceptions
