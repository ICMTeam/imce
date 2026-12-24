// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.sparse.cusparse.no_exceptions: the public header of the
// cuSPARSE provider, through the layer's umbrella header, must compile
// without exceptions (CODING_STANDARD 3.8). Each public function is
// instantiated for one of its scalar types.
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] bool UsesEveryRoutine(const CsrMatrix<double>& a,
                                       const CsrMatrix<Complex<float>>& z,
                                       const ArrayView<double, 1>& x,
                                       const ArrayView<double, 1>& y,
                                       const ArrayView<Complex<float>, 2>& b,
                                       const ArrayView<Complex<float>, 2>& c) {
  return CusparseProviderBuilt() && CusparseMv(1.0, a, x, 0.0, y).ok() &&
         CusparseMm(Complex<float>(1), z, b, Complex<float>(0), c).ok() &&
         CusparseTriangularSolve(SparseTriangle::kUpper, SparseDiagonal::kUnit,
                                 1.0, a, x, y)
             .ok();
}

}  // namespace
}  // namespace imce
