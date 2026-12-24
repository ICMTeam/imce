// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.sparse.no_exceptions:
// the public headers of foundation/sparse, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). Each
// public function is instantiated for one of its scalar types.
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] bool UsesEveryRoutine(
    Array<index_t, 1>& offsets, Array<index_t, 1>& indices,
    Array<double, 1>& values, const ArrayView<double, 1>& x,
    const ArrayView<double, 1>& y, const ArrayView<double, 2>& b,
    const ArrayView<double, 2>& c, Array<Complex<float>, 1>& cvalues) {
  Result<CsrMatrix<double>> csr =
      MakeCsr<double>(1, 1, offsets, indices, values);
  Result<CscMatrix<double>> csc =
      MakeCsc<double>(1, 1, offsets, indices, values);
  Result<CooMatrix<Complex<float>>> coo =
      MakeCoo<Complex<float>>(1, 1, offsets, indices, cvalues);
  if (!csr.ok() || !csc.ok() || !coo.ok()) {
    return false;
  }
  const DuplicatePolicy sum = DuplicatePolicy::kSum;
  const ExplicitZeros keep = ExplicitZeros::kKeep;
  bool ok = ToSpace(*csr, MemorySpace::kHost).ok() &&
            ToSpace(*csc, MemorySpace::kHost).ok() &&
            ToSpace(*coo, MemorySpace::kHost).ok();
  ok = ok && ToCsr(*coo, sum, keep).ok() && ToCsc(*coo, sum, keep).ok() &&
       ToCsc(*csr).ok() && ToCsr(*csc).ok() && ToCoo(*csr).ok() &&
       ToCoo(*csc).ok() && CsrFromDense<double>(b).ok() &&
       ToDense(*csr, c).ok();
  ok = ok && SparseMv(1.0, *csr, x, 0.0, y).ok() &&
       SparseMm(1.0, *csr, b, 0.0, c).ok() &&
       SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kNonUnit,
                             1.0, *csr, x, y)
           .ok() &&
       SparseAdd(1.0, *csr, 1.0, *csr, keep).ok() &&
       SparseMultiply(*csr, *csr, keep).ok() && SparseTranspose(*csr).ok() &&
       SparseConjugateTranspose(*csr).ok();
  return ok;
}

}  // namespace
}  // namespace imce
