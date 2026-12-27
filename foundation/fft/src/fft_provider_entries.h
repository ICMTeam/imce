// SPDX-License-Identifier: Apache-2.0
// The provider entries of foundation/fft (CTX-F-FFT, ADR 0016): FFTW on
// host data (fft_fftw.cc) and cuFFT on device data (fft_cufft.cc). Each
// transforms in place `outer` blocks of `inner` lines of length n (element
// j of line q of block o at q + inner (j + n o)), unscaled, with the sign
// of fft.h. fft_provider.cc calls them only when the provider is built in
// and selected; without the provider each returns ErrorCode::kUnavailable.
#ifndef IMCE_FOUNDATION_FFT_SRC_FFT_PROVIDER_ENTRIES_H_
#define IMCE_FOUNDATION_FFT_SRC_FFT_PROVIDER_ENTRIES_H_

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

namespace imce::internal_fft_provider {

Status FftwLines(Complex<float>* work, index_t n, index_t inner, index_t outer,
                 bool backward) noexcept;
Status FftwLines(Complex<double>* work, index_t n, index_t inner, index_t outer,
                 bool backward) noexcept;

Status CufftLines(Complex<float>* work, index_t n, index_t inner, index_t outer,
                  bool backward) noexcept;
Status CufftLines(Complex<double>* work, index_t n, index_t inner,
                  index_t outer, bool backward) noexcept;

}  // namespace imce::internal_fft_provider

#endif  // IMCE_FOUNDATION_FFT_SRC_FFT_PROVIDER_ENTRIES_H_
