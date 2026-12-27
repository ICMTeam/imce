// SPDX-License-Identifier: Apache-2.0
// The FFTW provider of foundation/fft (CTX-F-FFT, ADR 0016). In a build with
// IMCE_WITH_FFTW each call makes one FFTW plan of the line transforms
// (fftw_plan_guru64_dft, or fftwf_plan_guru64_dft for float: a rank-1
// transform of length n and stride inner, repeated over the inner lines
// and the outer blocks) with FFTW_ESTIMATE, which does not touch the
// array, on the work array itself, executes it in place and destroys it.
// FFTW's planner is not thread-safe, so planning and destruction hold a
// lock; execution does not. Complex<T> is stored as FFTW's complex type
// (real part, then imaginary part). Without the provider every entry
// returns ErrorCode::kUnavailable.
#include "fft_provider_entries.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

#ifdef IMCE_WITH_FFTW
#include <fftw3.h>

#include <cstddef>
#include <mutex>
#endif

namespace imce::internal_fft_provider {

#ifdef IMCE_WITH_FFTW

namespace {

static_assert(sizeof(Complex<double>) == sizeof(fftw_complex));
static_assert(sizeof(Complex<float>) == sizeof(fftwf_complex));

// Serialises the planner and plan destruction of both precisions.
std::mutex& PlannerLock() noexcept {
  static std::mutex lock;
  return lock;
}

// The dimensions of the line transforms: the transform of length n and
// stride inner, the loops over the inner lines (stride 1) and the outer
// blocks (stride n inner).
template <class IoDim>
void Describe(index_t n, index_t inner, index_t outer, IoDim& dim,
              IoDim (&loops)[2]) noexcept {
  dim.n = static_cast<std::ptrdiff_t>(n);
  dim.is = static_cast<std::ptrdiff_t>(inner);
  dim.os = static_cast<std::ptrdiff_t>(inner);
  loops[0].n = static_cast<std::ptrdiff_t>(inner);
  loops[0].is = 1;
  loops[0].os = 1;
  loops[1].n = static_cast<std::ptrdiff_t>(outer);
  loops[1].is = static_cast<std::ptrdiff_t>(n * inner);
  loops[1].os = static_cast<std::ptrdiff_t>(n * inner);
}

Status PlanFailed() noexcept {
  return Status(ErrorCode::kProvider, "FFTW could not plan the transform",
                "fftw");
}

}  // namespace

Status FftwLines(Complex<double>* work, index_t n, index_t inner, index_t outer,
                 bool backward) noexcept {
  fftw_iodim64 dim{};
  fftw_iodim64 loops[2]{};
  Describe(n, inner, outer, dim, loops);
  auto* data = reinterpret_cast<fftw_complex*>(work);
  fftw_plan plan = nullptr;
  {
    const std::lock_guard<std::mutex> hold(PlannerLock());
    plan = fftw_plan_guru64_dft(1, &dim, 2, loops, data, data,
                                backward ? FFTW_BACKWARD : FFTW_FORWARD,
                                FFTW_ESTIMATE);
  }
  if (plan == nullptr) {
    return PlanFailed();
  }
  fftw_execute(plan);
  const std::lock_guard<std::mutex> hold(PlannerLock());
  fftw_destroy_plan(plan);
  return Status::Ok();
}

Status FftwLines(Complex<float>* work, index_t n, index_t inner, index_t outer,
                 bool backward) noexcept {
  fftwf_iodim64 dim{};
  fftwf_iodim64 loops[2]{};
  Describe(n, inner, outer, dim, loops);
  auto* data = reinterpret_cast<fftwf_complex*>(work);
  fftwf_plan plan = nullptr;
  {
    const std::lock_guard<std::mutex> hold(PlannerLock());
    plan = fftwf_plan_guru64_dft(1, &dim, 2, loops, data, data,
                                 backward ? FFTW_BACKWARD : FFTW_FORWARD,
                                 FFTW_ESTIMATE);
  }
  if (plan == nullptr) {
    return PlanFailed();
  }
  fftwf_execute(plan);
  const std::lock_guard<std::mutex> hold(PlannerLock());
  fftwf_destroy_plan(plan);
  return Status::Ok();
}

#else

namespace {

Status NotBuilt() noexcept {
  return Status(ErrorCode::kUnavailable,
                "the FFTW provider is not built in (IMCE_WITH_FFTW)");
}

}  // namespace

Status FftwLines(Complex<double>* /*work*/, index_t /*n*/, index_t /*inner*/,
                 index_t /*outer*/, bool /*backward*/) noexcept {
  return NotBuilt();
}

Status FftwLines(Complex<float>* /*work*/, index_t /*n*/, index_t /*inner*/,
                 index_t /*outer*/, bool /*backward*/) noexcept {
  return NotBuilt();
}

#endif

}  // namespace imce::internal_fft_provider
