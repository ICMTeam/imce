// SPDX-License-Identifier: Apache-2.0
// The selection of the providers of foundation/fft (CTX-F-FFT, ADR 0016)
// and the dispatch of the line transforms to them (fft_provider.h).
#include "imce/foundation/fft/fft_provider.h"

#include <atomic>
#include <cstdint>

#include "fft_provider_entries.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace {

#ifdef IMCE_WITH_FFTW
constexpr bool kFftwBuilt = true;
#else
constexpr bool kFftwBuilt = false;
#endif
#ifdef IMCE_WITH_CUFFT
constexpr bool kCufftBuilt = true;
#else
constexpr bool kCufftBuilt = false;
#endif

// The selected provider of each space; the space's provider by default
// when it is built in (constant-initialised, so valid before any dynamic
// initialisation).
std::atomic<FftProvider> host_selected{kFftwBuilt ? FftProvider::kFftw
                                                  : FftProvider::kImce};
std::atomic<FftProvider> device_selected{kCufftBuilt ? FftProvider::kCufft
                                                     : FftProvider::kImce};

// The line transforms each provider has completed without error.
std::atomic<std::uint64_t> fftw_lines{0};
std::atomic<std::uint64_t> cufft_lines{0};

template <class R>
Status Dispatch(FftProvider provider, MemorySpace space, Complex<R>* work,
                index_t n, index_t inner, index_t outer, bool backward,
                bool* served) noexcept {
  *served = false;
  if (n < 2 || inner < 1 || outer < 1) {
    return Status::Ok();
  }
  if (provider == FftProvider::kFftw && space == MemorySpace::kHost &&
      kFftwBuilt) {
    *served = true;
    Status done =
        internal_fft_provider::FftwLines(work, n, inner, outer, backward);
    if (done.ok()) {
      fftw_lines.fetch_add(1);
    }
    return done;
  }
  if (provider == FftProvider::kCufft && space == MemorySpace::kDevice &&
      kCufftBuilt) {
    *served = true;
    Status done =
        internal_fft_provider::CufftLines(work, n, inner, outer, backward);
    if (done.ok()) {
      cufft_lines.fetch_add(1);
    }
    return done;
  }
  return Status::Ok();
}

}  // namespace

bool FftProviderBuilt(FftProvider provider) noexcept {
  switch (provider) {
    case FftProvider::kImce:
      return true;
    case FftProvider::kFftw:
      return kFftwBuilt;
    case FftProvider::kCufft:
      return kCufftBuilt;
  }
  return false;
}

Status SelectFftProvider(MemorySpace space, FftProvider provider) noexcept {
  const bool known = provider == FftProvider::kImce ||
                     provider == FftProvider::kFftw ||
                     provider == FftProvider::kCufft;
  const bool host = space == MemorySpace::kHost;
  const bool device = space == MemorySpace::kDevice;
  if (!known || (!host && !device)) {
    return Status(ErrorCode::kInvalidArgument,
                  "an FFT provider or memory space outside the enumerators");
  }
  if ((host && provider == FftProvider::kCufft) ||
      (device && provider == FftProvider::kFftw)) {
    return Status(ErrorCode::kInvalidArgument,
                  "this FFT provider does not serve this memory space");
  }
  if (!FftProviderBuilt(provider)) {
    return Status(ErrorCode::kUnavailable,
                  "the FFT provider is not built in (IMCE_WITH_FFTW, "
                  "IMCE_WITH_CUFFT)");
  }
  (host ? host_selected : device_selected).store(provider);
  return Status::Ok();
}

FftProvider SelectedFftProvider(MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return host_selected.load();
  }
  if (space == MemorySpace::kDevice) {
    return device_selected.load();
  }
  return FftProvider::kImce;
}

std::uint64_t FftProviderLineCount(FftProvider provider) noexcept {
  switch (provider) {
    case FftProvider::kFftw:
      return fftw_lines.load();
    case FftProvider::kCufft:
      return cufft_lines.load();
    case FftProvider::kImce:
      return 0;
  }
  return 0;
}

namespace internal_fft_provider {

Status Lines(FftProvider provider, MemorySpace space, Complex<float>* work,
             index_t n, index_t inner, index_t outer, bool backward,
             bool* served) noexcept {
  return Dispatch(provider, space, work, n, inner, outer, backward, served);
}

Status Lines(FftProvider provider, MemorySpace space, Complex<double>* work,
             index_t n, index_t inner, index_t outer, bool backward,
             bool* served) noexcept {
  return Dispatch(provider, space, work, n, inner, outer, backward, served);
}

}  // namespace internal_fft_provider
}  // namespace imce
