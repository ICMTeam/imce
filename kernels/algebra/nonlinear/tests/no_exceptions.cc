// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.nonlinear.
// no_exceptions: the public headers of the nonlinear solvers, through the
// layer's umbrella header, must compile without exceptions
// (CODING_STANDARD 3.8), with every solver instantiated (each with every
// Jacobian or product argument it accepts).
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_nonlinear_no_exceptions {

Status Residual(const VectorView& x, const VectorView& f) {
  for (index_t i = 0; i < x.size(); ++i) {
    f(i) = x(i);
  }
  return Status::Ok();
}

Status Jacobian(const VectorView& x, const MatrixView& j) {
  for (index_t r = 0; r < x.size(); ++r) {
    for (index_t c = 0; c < x.size(); ++c) {
      j(r, c) = r == c ? 1.0 : 0.0;
    }
  }
  return Status::Ok();
}

Status Product(const VectorView& /*x*/, const VectorView& v,
               const VectorView& jv) {
  for (index_t i = 0; i < v.size(); ++i) {
    jv(i) = v(i);
  }
  return Status::Ok();
}

Status Scalar(double x, double& value) {
  value = x;
  return Status::Ok();
}

Status UsesEveryFunction(const VectorView& x, double& root) {
  NonlinearReport report;
  AlgebraWork work;
  Status status =
      SolveFixedPoint(Residual, x, FixedPointOptions(), report, work);
  if (status.ok()) {
    status = SolveNonlinearNewton(Residual, Jacobian, x,
                                  NonlinearNewtonOptions(), report, work);
  }
  if (status.ok()) {
    status = SolveNonlinearNewton(Residual, FiniteDifferenceJacobian{}, x,
                                  NonlinearNewtonOptions(), report, work);
  }
  if (status.ok()) {
    status = SolveNewtonKrylov(Residual, Product, x, NewtonKrylovOptions(),
                               report, work);
  }
  if (status.ok()) {
    status = SolveNewtonKrylov(Residual, FiniteDifferenceProduct{}, x,
                               NewtonKrylovOptions(), report, work);
  }
  if (status.ok()) {
    BracketReport bracket;
    status = SolveBracketed(Scalar, -1.0, 1.0, BracketOptions(), root, bracket,
                            work);
  }
  return status;
}

}  // namespace imce::internal_nonlinear_no_exceptions
