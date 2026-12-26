// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.linalg.factor.no_exceptions: the public header of
// foundation/linalg/factor, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8).
#include "imce/foundation.h"

namespace imce::factor_no_exceptions {

template <class T>
[[maybe_unused]] Status UsesEveryFunction(const ArrayView<T, 2>& a,
                                          const ArrayView<T, 2>& b,
                                          const ArrayView<T, 1>& v,
                                          const ArrayView<T, 1>& w,
                                          const ArrayView<index_t, 1>& p) {
  if (!SelectFactorProvider(MemorySpace::kHost, FactorProvider::kImce).ok() ||
      !FactorProviderBuilt(SelectedFactorProvider(MemorySpace::kHost)) ||
      !LuFactor<T>(a, p).ok() || !LuSolve<T>(a, p, b).ok() ||
      !CholeskyFactor<T>(a).ok() || !CholeskySolve<T>(a, b).ok() ||
      !LdltFactor<T>(a, p).ok() || !LdltSolve<T>(a, p, b).ok() ||
      !QrFactor<T>(a, v).ok() || !QrPivotedFactor<T>(a, p, v).ok() ||
      !QrApplyQ<T>(QrOperation::kQ, a, v, b).ok() ||
      !LeastSquares<T>(a, b).ok() || !SingularValues<T>(a, v).ok() ||
      !Svd<T>(a, v, b, b).ok() ||
      !SymmetricEigen<T>(EigenVectors::kYes, a, v).ok() ||
      !GeneralEigenvalues<T>(a, v, w).ok() || !Determinant<T>(a, p).ok()) {
    return Status(ErrorCode::kInternal, "factor");
  }
  return Inverse<T>(a, p, b);
}

template Status UsesEveryFunction<float>(const ArrayView<float, 2>&,
                                         const ArrayView<float, 2>&,
                                         const ArrayView<float, 1>&,
                                         const ArrayView<float, 1>&,
                                         const ArrayView<index_t, 1>&);
template Status UsesEveryFunction<double>(const ArrayView<double, 2>&,
                                          const ArrayView<double, 2>&,
                                          const ArrayView<double, 1>&,
                                          const ArrayView<double, 1>&,
                                          const ArrayView<index_t, 1>&);

}  // namespace imce::factor_no_exceptions
