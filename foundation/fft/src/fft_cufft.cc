// SPDX-License-Identifier: Apache-2.0
// The cuFFT provider of foundation/fft (CTX-F-FFT, ADR 0016). In a build
// with IMCE_WITH_CUFFT each call takes an error left by earlier device
// work, makes one cuFFT plan through the 64-bit entry
// (cufftMakePlanMany64; Z2Z for double, C2C for float) and executes it in
// place on the default stream, where ParallelFor launches: for inner = 1
// one batch of the outer lines (distance n), otherwise one batch of the
// inner lines (stride inner, distance 1) executed once per block. It waits
// for the stream before destroying the plan. Complex<T> is stored as
// cuFFT's complex type (real part, then imaginary part). Without the
// provider every entry returns ErrorCode::kUnavailable.
#include "fft_provider_entries.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

#ifdef IMCE_WITH_CUFFT
#include <cuda_runtime_api.h>
#include <cufft.h>

#include <cstddef>
#include <cstdint>

#include "imce/foundation/runtime/parallel.h"
#endif

namespace imce::internal_fft_provider {

#ifdef IMCE_WITH_CUFFT

namespace {

static_assert(sizeof(Complex<double>) == sizeof(cufftDoubleComplex));
static_assert(sizeof(Complex<float>) == sizeof(cufftComplex));

Status CufftStatus(cufftResult result) noexcept {
  if (result == CUFFT_SUCCESS) {
    return Status::Ok();
  }
  const ErrorCode code = result == CUFFT_ALLOC_FAILED ? ErrorCode::kAllocation
                                                      : ErrorCode::kProvider;
  return Status(code, "a cuFFT call failed", "cufft",
                static_cast<std::int64_t>(result));
}

Status CudaStatus(cudaError_t error) noexcept {
  if (error == cudaSuccess) {
    return Status::Ok();
  }
  return Status(ErrorCode::kProvider, cudaGetErrorString(error), "cuda",
                static_cast<std::int64_t>(error));
}

void Keep(Status& first, const Status& next) noexcept {
  if (first.ok() && !next.ok()) {
    static_cast<void>(first = next);
  }
}

cufftResult Execute(cufftHandle plan, Complex<double>* data,
                    int direction) noexcept {
  auto* native = reinterpret_cast<cufftDoubleComplex*>(data);
  return cufftExecZ2Z(plan, native, native, direction);
}

cufftResult Execute(cufftHandle plan, Complex<float>* data,
                    int direction) noexcept {
  auto* native = reinterpret_cast<cufftComplex*>(data);
  return cufftExecC2C(plan, native, native, direction);
}

template <class R>
Status Lines(Complex<R>* work, index_t n, index_t inner, index_t outer,
             bool backward) noexcept {
  Status status = internal_parallel::TakeLastError();
  if (!status.ok()) {
    return status;
  }
  cufftHandle plan = 0;
  Status created = CufftStatus(cufftCreate(&plan));
  if (!created.ok()) {
    return created;
  }
  constexpr cufftType kType =
      sizeof(R) == sizeof(double) ? CUFFT_Z2Z : CUFFT_C2C;
  long long length = n;
  long long embed = n;
  const bool one_block = inner == 1;
  const long long stride = one_block ? 1 : inner;
  const long long distance = one_block ? n : 1;
  const long long batch = one_block ? outer : inner;
  std::size_t scratch = 0;
  Keep(status, CufftStatus(cufftMakePlanMany64(
                   plan, 1, &length, &embed, stride, distance, &embed, stride,
                   distance, kType, batch, &scratch)));
  const int direction = backward ? CUFFT_INVERSE : CUFFT_FORWARD;
  const index_t blocks = one_block ? 1 : outer;
  for (index_t o = 0; o < blocks && status.ok(); ++o) {
    Keep(status, CufftStatus(Execute(plan, work + (o * n * inner), direction)));
  }
  Keep(status, CudaStatus(cudaStreamSynchronize(nullptr)));
  Keep(status, CufftStatus(cufftDestroy(plan)));
  return status;
}

}  // namespace

Status CufftLines(Complex<double>* work, index_t n, index_t inner,
                  index_t outer, bool backward) noexcept {
  return Lines(work, n, inner, outer, backward);
}

Status CufftLines(Complex<float>* work, index_t n, index_t inner, index_t outer,
                  bool backward) noexcept {
  return Lines(work, n, inner, outer, backward);
}

#else

namespace {

Status NotBuilt() noexcept {
  return Status(ErrorCode::kUnavailable,
                "the cuFFT provider is not built in (IMCE_WITH_CUFFT)");
}

}  // namespace

Status CufftLines(Complex<double>* /*work*/, index_t /*n*/, index_t /*inner*/,
                  index_t /*outer*/, bool /*backward*/) noexcept {
  return NotBuilt();
}

Status CufftLines(Complex<float>* /*work*/, index_t /*n*/, index_t /*inner*/,
                  index_t /*outer*/, bool /*backward*/) noexcept {
  return NotBuilt();
}

#endif

}  // namespace imce::internal_fft_provider
