// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.linalg.blas23.no_exceptions: the public headers of
// foundation/linalg/blas23, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). Each routine is
// instantiated for one of its scalar types.
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] bool UsesEveryRoutine(const ArrayView<double, 2>& a,
                                       const ArrayView<double, 1>& x,
                                       const ArrayView<double, 1>& y,
                                       const ArrayView<Complex<float>, 2>& ca,
                                       const ArrayView<Complex<float>, 1>& cx,
                                       const ArrayView<Complex<float>, 1>& cy) {
  const Transpose n = Transpose::kNo;
  const Triangle u = Triangle::kUpper;
  const Diagonal d = Diagonal::kNonUnit;
  const Side l = Side::kLeft;
  const Complex<float> one(1.0F);
  bool ok = BlasProviderBuilt(BlasProvider::kImce) &&
            SelectBlasProvider(SelectedBlasProvider()).ok();
  ok = ok && Gemv(n, 1.0, a, x, 0.0, y).ok() &&
       Gbmv(n, 1, 0, 0, 1.0, a, x, 0.0, y).ok() &&
       Hemv(u, one, ca, cx, one, cy).ok() &&
       Hbmv(u, 0, one, ca, cx, one, cy).ok() &&
       Hpmv(u, one, cx, cx, one, cy).ok() && Symv(u, 1.0, a, x, 0.0, y).ok() &&
       Sbmv(u, 0, 1.0, a, x, 0.0, y).ok() && Spmv(u, 1.0, x, x, 0.0, y).ok();
  ok = ok && Trmv(u, n, d, a, y).ok() && Tbmv(u, n, d, 0, a, y).ok() &&
       Tpmv(u, n, d, x, y).ok() && Trsv(u, n, d, a, y).ok() &&
       Tbsv(u, n, d, 0, a, y).ok() && Tpsv(u, n, d, x, y).ok();
  ok = ok && Ger(1.0, x, x, a).ok() && Geru(one, cx, cx, ca).ok() &&
       Gerc(one, cx, cx, ca).ok() && Her(u, 1.0F, cx, ca).ok() &&
       Hpr(u, 1.0F, cx, cy).ok() && Her2(u, one, cx, cx, ca).ok() &&
       Hpr2(u, one, cx, cx, cy).ok() && Syr(u, 1.0, x, a).ok() &&
       Spr(u, 1.0, x, y).ok() && Syr2(u, 1.0, x, x, a).ok() &&
       Spr2(u, 1.0, x, x, y).ok();
  ok = ok && Gemm(n, n, 1.0, a, a, 0.0, a).ok() &&
       Symm(l, u, 1.0, a, a, 0.0, a).ok() &&
       Hemm(l, u, one, ca, ca, one, ca).ok() &&
       Syrk(u, n, 1.0, a, 0.0, a).ok() && Herk(u, n, 1.0F, ca, 1.0F, ca).ok() &&
       Syr2k(u, n, 1.0, a, a, 0.0, a).ok() &&
       Her2k(u, n, one, ca, ca, 1.0F, ca).ok() &&
       Trmm(l, u, n, d, 1.0, a, a).ok() && Trsm(l, u, n, d, 1.0, a, a).ok();
  return ok;
}

}  // namespace
}  // namespace imce
