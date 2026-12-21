// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.time.semidiscrete.
// no_exceptions: the public header of kernels.time.semidiscrete, through the
// layer's umbrella header, must compile without exceptions (CODING_STANDARD
// 3.8). The foundation umbrella provides the foundation types the calls use.
#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const SymmetricTridiagonalView& op,
                                          const ArrayView<double, 1>& u,
                                          const ArrayView<double, 1>& scratch) {
  const auto g = [](double, const ArrayView<double, 1>&) noexcept {
    return Status::Ok();
  };
  const auto e = [](double, const ArrayView<double, 1>&,
                    const ArrayView<double, 1>&) noexcept {
    return Status::Ok();
  };
  ImexWork work;
  const StageSolveOptions solve;
  static_assert(DescribeImexMethod(ImexMethod::kImexEuler).order == 1);
  static_assert(IsImexMethod(ImexMethod::kImexArs222));
  if (Status s = IntegrateImex(ImexMethod::kImexEuler, op, g, NoExplicitTerm{},
                               0.0, 1.0, 4, solve, u, scratch, work);
      !s.ok()) {
    return s;
  }
  return IntegrateImex(ImexMethod::kImexArs222, op, g, e, 0.0, 1.0, 4, solve, u,
                       scratch, work);
}

}  // namespace
}  // namespace imce
