// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The providers of the transforms of fft.h and trig_transform.h
 *   (ADR 0016): the IMCE implementation, always built, and the optional
 *   FFTW (host) and cuFFT (device) providers, and their selection.
 *
 * **What a provider computes.** Every routine of fft.h and
 * trig_transform.h reduces its work to complex transforms of length
 * @f$n@f$ along one dimension of a contiguous work array (fft_internal.h,
 * "Work arrays"): the complex transforms of Fft(), RealFft() and
 * InverseRealFft() along each dimension in turn, and the complex
 * transform of length @f$L@f$ (fft_internal.h, the trigonometric
 * factors) along the transformed dimension of TrigTransform(). A
 * provider computes exactly those line transforms, unscaled and with the
 * sign of fft.h; the copies, the Hermitian part, the half-spectrum and
 * the pre- and post-factors of the trigonometric transforms stay IMCE
 * code, so the definitions, refusals and operands of the routines do not
 * depend on the provider.
 *
 * **Providers.** FftProvider::kFftw (CMake option `IMCE_WITH_FFTW`, OFF
 * by default) computes the host lines with one FFTW plan per call
 * (`fftw_plan_guru64_dft`, or `fftwf_` for float, planned with
 * `FFTW_ESTIMATE` on the work array itself, which estimation leaves
 * unchanged; planning is serialised by a lock, as FFTW requires).
 * FftProvider::kCufft (`IMCE_WITH_CUFFT`, OFF by default, CUDA build only)
 * computes the device lines with a cuFFT plan per call through its 64-bit
 * entry (`cufftMakePlanMany64`, Z2Z or C2C) on the default stream, where
 * ParallelFor launches, and waits for it before the plan is destroyed.
 * FFTW is GPL-2.0-or-later: a binary built with it is covered by the GPL,
 * and IMCE's release artifacts are built without it (ADR 0016 rule 6).
 *
 * **Selection.** Each space has a selected provider for the process: by
 * default the provider of that space when it is built in, otherwise
 * FftProvider::kImce. A call reads the selection of its space once,
 * after its checks, and uses it for every line transform of the call.
 *
 * **Accuracy.** Each provider is backward stable as the IMCE
 * implementation is; the results of two providers agree within the sum
 * of their errors, not bit for bit (ADR 0016, risks). The tests of the
 * module state the tolerances they check.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_FFT_FFT_PROVIDER_H_
#define IMCE_FOUNDATION_FFT_FFT_PROVIDER_H_

#include <cstdint>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief The implementations of the line transforms of foundation.fft
 *   (ADR 0016).
 * @ingroup imce_foundation
 */
enum class FftProvider : std::uint8_t {
  kImce,   ///< IMCE's own, through ParallelFor (always built; both spaces).
  kFftw,   ///< FFTW, built with `IMCE_WITH_FFTW` (host operands).
  kCufft,  ///< cuFFT, built with `IMCE_WITH_CUFFT` (device operands).
};

/**
 * @brief Whether a provider is built in.
 * @param[in] provider The provider.
 * @return `true` for FftProvider::kImce, for FftProvider::kFftw in a
 *   build with `IMCE_WITH_FFTW` and for FftProvider::kCufft in a build
 *   with `IMCE_WITH_CUFFT`; `false` otherwise.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool FftProviderBuilt(FftProvider provider) noexcept;

/**
 * @brief Selects, for the process, the provider of the transforms whose
 *   operands are in `space`.
 * @param[in] space MemorySpace::kHost (FftProvider::kImce or
 *   FftProvider::kFftw) or MemorySpace::kDevice (FftProvider::kImce or
 *   FftProvider::kCufft).
 * @param[in] provider The provider.
 * @return OK; ErrorCode::kInvalidArgument for a space or a provider
 *   outside the enumerators, or a provider that does not serve `space`;
 *   ErrorCode::kUnavailable for a provider not built in. A refused call
 *   leaves the selection unchanged.
 * @note Thread-safe; a transform already running keeps the provider it
 *   read.
 * @ingroup imce_foundation
 */
Status SelectFftProvider(MemorySpace space, FftProvider provider) noexcept;

/**
 * @brief The selected provider of the transforms whose operands are in
 *   `space`.
 * @param[in] space The space.
 * @return For the host, FftProvider::kFftw when it is built in and was
 *   not deselected, otherwise FftProvider::kImce; for the device,
 *   FftProvider::kCufft when it is built in and was not deselected,
 *   otherwise FftProvider::kImce; FftProvider::kImce for a space outside
 *   the enumerators.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] FftProvider SelectedFftProvider(MemorySpace space) noexcept;

/**
 * @brief The number of line transforms a provider has completed without
 *   error in the process since it started: one per dimension of extent
 *   above 1 of a Fourier transform, one per dimension of a trigonometric
 *   transform. A provider call that fails is not counted; the count grows
 *   after the provider returns.
 * @param[in] provider FftProvider::kFftw or FftProvider::kCufft.
 * @return The count; 0 for FftProvider::kImce and for a value outside
 *   the enumerators.
 * @note Thread-safe. It shows which provider served the calls of a run
 *   (ADR 0016 rule 4).
 * @ingroup imce_foundation
 */
[[nodiscard]] std::uint64_t FftProviderLineCount(FftProvider provider) noexcept;

namespace internal_fft_provider {

/**
 * @brief Transforms, in place, `outer` blocks of `inner` lines of length
 *   `n`, element @f$j@f$ of line @f$q@f$ of block @f$o@f$ at
 *   @f$q + inner (j + n o)@f$, with `provider` (FFTW for host data, cuFFT
 *   for device data), unscaled, with the sign of fft.h.
 * @param[in] provider The provider the call read; FftProvider::kImce, or
 *   a provider that does not serve `space`, computes nothing.
 * @param[in] space The space of `work`.
 * @param[in,out] work The data.
 * @param[in] n The length, at least 2.
 * @param[in] inner The lines per block, at least 1.
 * @param[in] outer The blocks, at least 1.
 * @param[in] backward Whether the transforms are backward.
 * @param[out] served Whether the provider computed the lines.
 * @return OK; ErrorCode::kProvider or ErrorCode::kAllocation for a
 *   failure of the provider (`*served` then true).
 * @ingroup imce_foundation
 */
Status Lines(FftProvider provider, MemorySpace space, Complex<float>* work,
             index_t n, index_t inner, index_t outer, bool backward,
             bool* served) noexcept;

/**
 * @brief Lines() for double precision: transforms, in place, `outer`
 *   blocks of `inner` lines of length `n` of `work` with `provider`.
 * @param[in] provider The provider the call read; FftProvider::kImce, or
 *   a provider that does not serve `space`, computes nothing.
 * @param[in] space The space of `work`.
 * @param[in,out] work The data.
 * @param[in] n The length, at least 2.
 * @param[in] inner The lines per block, at least 1.
 * @param[in] outer The blocks, at least 1.
 * @param[in] backward Whether the transforms are backward.
 * @param[out] served Whether the provider computed the lines.
 * @return OK; ErrorCode::kProvider or ErrorCode::kAllocation for a
 *   failure of the provider (`*served` then true).
 * @ingroup imce_foundation
 */
Status Lines(FftProvider provider, MemorySpace space, Complex<double>* work,
             index_t n, index_t inner, index_t outer, bool backward,
             bool* served) noexcept;

}  // namespace internal_fft_provider

}  // namespace imce

#endif  // IMCE_FOUNDATION_FFT_FFT_PROVIDER_H_
