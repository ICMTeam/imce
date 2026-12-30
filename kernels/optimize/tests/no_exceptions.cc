// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.optimize.no_exceptions: the
// public headers of kernels.optimize, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8), with every
// minimiser instantiated.
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_optimize_no_exceptions {

using Vector = ArrayView<double, 1>;
using Matrix = ArrayView<double, 2>;

Status Objective(const Vector& x, double& value, const Vector& gradient) {
  value = 0.0;
  for (index_t i = 0; i < x.size(); ++i) {
    value += x(i) * x(i);
    gradient(i) = 2.0 * x(i);
  }
  return Status::Ok();
}

Status Value(const Vector& x, double& value) {
  value = 0.0;
  for (index_t i = 0; i < x.size(); ++i) {
    value += x(i) * x(i);
  }
  return Status::Ok();
}

Status Identity(const Vector& x, const Vector& r) {
  for (index_t i = 0; i < x.size(); ++i) {
    r(i) = x(i);
  }
  return Status::Ok();
}

Status Unit(const Vector& x, const Matrix& m) {
  for (index_t c = 0; c < m.extent(1); ++c) {
    for (index_t r = 0; r < m.extent(0); ++r) {
      m(r, c) = r == c ? 1.0 : 0.0;
    }
  }
  (void)x;
  return Status::Ok();
}

Status Sum(const Vector& x, const Vector& c) {
  double sum = 0.0;
  for (index_t i = 0; i < x.size(); ++i) {
    sum += x(i);
  }
  c(0) = sum - 1.0;
  return Status::Ok();
}

Status SumJacobian(const Vector& x, const Matrix& a) {
  for (index_t i = 0; i < x.size(); ++i) {
    a(0, i) = 1.0;
  }
  return Status::Ok();
}

Status LagrangianHessian(const Vector& x, const Vector& /*lambda*/,
                         const Matrix& w) {
  return Unit(x, w);
}

Status UsesEveryFunction(const Vector& x, const Vector& lower,
                         const Vector& upper, const Vector& lambda) {
  OptimizeReport report;
  Status status =
      MinimizeUnconstrained(Objective, x, UnconstrainedOptions(), report);
  if (status.ok()) {
    status =
        MinimizeNewton(Objective, Unit, x, NewtonOptimizeOptions(), report);
  }
  if (status.ok()) {
    status = MinimizeLeastSquares(Identity, Unit, x.size(), x,
                                  LeastSquaresOptions(), report);
  }
  if (status.ok()) {
    status = MinimizeBoundConstrained(Objective, lower, upper, x,
                                      BoundOptions(), report);
  }
  if (status.ok()) {
    status =
        MinimizeAugmentedLagrangian(Objective, Sum, SumJacobian, 1, x, lambda,
                                    AugmentedLagrangianOptions(), report);
  }
  if (status.ok()) {
    status = MinimizeSqp(Objective, Sum, SumJacobian, LagrangianHessian, 1, x,
                         lambda, SqpOptions(), report);
  }
  if (status.ok()) {
    status = MinimizeNelderMead(Value, x, NelderMeadOptions(), report);
  }
  return status;
}

}  // namespace imce::internal_optimize_no_exceptions
