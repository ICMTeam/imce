// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.fft.no_exceptions: the
// public headers of foundation/fft, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8). Each public
// function is instantiated for one precision and rank.
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] bool UsesEveryRoutine(const ArrayView<Complex<double>, 1>& a,
                                       const ArrayView<Complex<float>, 3>& b,
                                       const ArrayView<double, 2>& r,
                                       const ArrayView<Complex<double>, 2>& h,
                                       const ArrayView<float, 1>& t) {
  return Fft<double, 1>(FftDirection::kForward, a, a).ok() &&
         Fft<float, 3>(FftDirection::kBackward, b, b).ok() &&
         RealFft<double, 2>(r, h).ok() &&
         InverseRealFft<double, 2>(h, r).ok() &&
         TrigTransform<float, 1>(TrigKind::kDct2, t, t).ok() &&
         FftProviderBuilt(FftProvider::kFftw) &&
         SelectFftProvider(MemorySpace::kHost, FftProvider::kImce).ok() &&
         SelectedFftProvider(MemorySpace::kDevice) == FftProvider::kCufft &&
         FftProviderLineCount(FftProvider::kFftw) > 0;
}

}  // namespace
}  // namespace imce
