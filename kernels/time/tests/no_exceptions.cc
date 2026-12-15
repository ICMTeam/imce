// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.time.no_exceptions: the
// public headers of kernels.time, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation umbrella
// provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const VectorView& u,
                                          const MatrixView& levels) {
  static_assert(DescribeOdeMethod(OdeMethod::kHeunEuler21).order == 2);
  static_assert(IsStableStep(OdeMethod::kForwardEuler, 0.5, 1.0));
  static_assert(IsOdeMethod(OdeMethod::kBackwardEuler));
  if (!(AmplificationFactor(OdeMethod::kBackwardEuler, 1.0) > 0.0)) {
    return Status(ErrorCode::kInternal, "factor");
  }
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(u.size(), 50);
  if (!workspace.ok()) {
    return workspace.status();
  }
  const auto rhs = [](double, const VectorView& v,
                      const VectorView& f) noexcept {
    f(0) = -v(0);
    return Status::Ok();
  };
  const auto jacobian = [](double, const VectorView&,
                           const MatrixView& j) noexcept {
    j(0, 0) = -1.0;
    return Status::Ok();
  };
  OdeStepOptions options;
  options.relaxation_time = 1.0;
  TimeWork work;
  double indicator = 0.0;
  Status status = StepOde(OdeMethod::kBackwardEuler, rhs, jacobian, 0.0, 0.1, u,
                          options, *workspace, &indicator, work);
  if (!status.ok()) {
    return status;
  }
  status = IntegrateUniform(OdeMethod::kForwardEuler, rhs, jacobian, 0.0, 1.0,
                            10, u, options, *workspace, &levels, work);
  if (!status.ok()) {
    return status;
  }
  LocalStepControl control;
  control.tolerance = 1e-6;
  control.initial_step = 0.1;
  LocalStepReport report;
  if (!AcceptLocalStep(ProposeLocalStep(0.1, 1e-7, control), control) &&
      LargestStableExplicitStep(1.0) > 2.0) {
    return Status(ErrorCode::kInternal, "control");
  }
  return IntegrateHeunEulerLocal(rhs, 0.0, 1.0, u, control, options, *workspace,
                                 report, work);
}

}  // namespace
}  // namespace imce
