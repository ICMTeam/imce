// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.eigen.no_exceptions:
// the public header of the eigensolvers, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8), with
// SolveEigen() instantiated for float and double and every method.
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_eigen_no_exceptions {

template <class T>
Status Instantiate(const LinearOperator<T>& a, const LinearOperator<T>& b,
                   const EigenOutputs<T>& out) {
  EigenReport report;
  for (EigenMethod method :
       {EigenMethod::kPower, EigenMethod::kInverse, EigenMethod::kLanczos,
        EigenMethod::kArnoldi, EigenMethod::kLobpcg}) {
    EigenOptions<T> options;
    options.method = method;
    options.b = method == EigenMethod::kArnoldi ? nullptr : &b;
    Status solved = SolveEigen<T>(a, options, out, report);
    if (!solved.ok()) {
      return solved;
    }
  }
  return Status::Ok();
}

template Status Instantiate<float>(const LinearOperator<float>&,
                                   const LinearOperator<float>&,
                                   const EigenOutputs<float>&);
template Status Instantiate<double>(const LinearOperator<double>&,
                                    const LinearOperator<double>&,
                                    const EigenOutputs<double>&);

}  // namespace imce::internal_eigen_no_exceptions
