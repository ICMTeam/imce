// SPDX-License-Identifier: Apache-2.0
// The host-compiled half of imce.foundation.fft.mixed.cuda (CTX-F-FFT,
// A1): fft_mixed_host.cc, compiled by the host compiler, and
// cuda/fft_mixed.cu, compiled by nvcc, instantiate the same transforms in
// one program.
#ifndef IMCE_FOUNDATION_FFT_TESTS_FFT_MIXED_H_
#define IMCE_FOUNDATION_FFT_TESTS_FFT_MIXED_H_

#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"

namespace imce::internal_fft_test {

// The forward Fft<double, 1>, RealFft<double, 1> and
// TrigTransform<double, 1> (DCT-II) of host data, computed in the
// host-compiled translation unit; false when a call is refused.
bool HostCompiledTransforms(const std::vector<Complex<double>>& x,
                            const std::vector<double>& r,
                            std::vector<Complex<double>>& fft,
                            std::vector<Complex<double>>& half,
                            std::vector<double>& dct);

// The codes that Fft<double, 1>, RealFft<double, 1>, InverseRealFft<double,
// 1> and TrigTransform<double, 1> of the host-compiled translation unit
// return for device arrays (each must be ErrorCode::kUnavailable there).
std::vector<ErrorCode> HostCompiledDeviceCodes(
    const ArrayView<Complex<double>, 1>& c, const ArrayView<double, 1>& r,
    const ArrayView<Complex<double>, 1>& half);

}  // namespace imce::internal_fft_test

#endif  // IMCE_FOUNDATION_FFT_TESTS_FFT_MIXED_H_
