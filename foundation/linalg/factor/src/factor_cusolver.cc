// SPDX-License-Identifier: Apache-2.0
// The cuSOLVER provider of foundation/linalg/factor (CTX-F-FACTOR, ADR
// 0016). In a build with IMCE_WITH_CUSOLVER each entry calls the cuSOLVER
// dense routine of the name in factor_providers.h (cusolverDn<t>getrf,
// getrs, potrf, potrs, geqrf, ormqr, gesvd, syevd, with 32-bit integers;
// extents above INT_MAX are refused with ErrorCode::kOverflow) on the
// default stream, with the workspace, the pivots, the scalars of the
// reflectors and the status word allocated on the device through
// foundation.runtime; copying the status word back to the host waits for
// the work, so every entry completes before it returns. Each host thread
// creates its own handle on first use and keeps it for the life of the
// thread (never destroyed, so that no destruction runs after the CUDA
// context is torn down at exit). Without the provider every entry returns
// ErrorCode::kUnavailable.
#include "factor_providers.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

#ifdef IMCE_WITH_CUSOLVER
#include <cublas_api.h>
#include <cusolverDn.h>
#include <cusolver_common.h>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <type_traits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#endif

namespace imce::internal_factor {

#ifdef IMCE_WITH_CUSOLVER

bool CusolverBuilt() noexcept { return true; }

namespace {

Status FromCusolver(cusolverStatus_t status, const char* routine) noexcept {
  if (status == CUSOLVER_STATUS_SUCCESS) {
    return Status::Ok();
  }
  const ErrorCode code = status == CUSOLVER_STATUS_ALLOC_FAILED
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, routine, "cusolver", static_cast<std::int64_t>(status));
}

// The handle of the calling thread, created on first use.
Result<cusolverDnHandle_t> Handle() noexcept {
  thread_local cusolverDnHandle_t handle = nullptr;
  if (handle == nullptr) {
    const Status created = FromCusolver(cusolverDnCreate(&handle),
                                        "cusolverDnCreate");
    if (!created.ok()) {
      handle = nullptr;
      return created;
    }
  }
  return handle;
}

Status TooLarge() noexcept {
  return Status(ErrorCode::kOverflow,
                "an extent is above the 32-bit integers of cuSOLVER");
}

bool Fit(std::initializer_list<index_t> values, int* out) noexcept {
  int i = 0;
  for (const index_t v : values) {
    if (v < 0 || v > INT_MAX) {
      return false;
    }
    out[i++] = static_cast<int>(v);
  }
  return true;
}

// A device array of n elements (at least 1).
template <class T>
Result<Buffer<T>> OnDevice(index_t n) noexcept {
  return CreateBuffer<T>(MemorySpace::kDevice, std::max<index_t>(n, 1));
}

template <class T>
Status ToDevice(T* device, const T* host, index_t n) noexcept {
  if (n == 0) {
    return Status::Ok();
  }
  return internal_buffer::CopyBytes(device, MemorySpace::kDevice, host,
                                    MemorySpace::kHost,
                                    static_cast<std::size_t>(n) * sizeof(T));
}

template <class T>
Status ToHost(T* host, const T* device, index_t n) noexcept {
  if (n == 0) {
    return Status::Ok();
  }
  return internal_buffer::CopyBytes(host, MemorySpace::kHost, device,
                                    MemorySpace::kDevice,
                                    static_cast<std::size_t>(n) * sizeof(T));
}

// The scratch of one call: the workspace, the status word.
template <class T>
struct Scratch {
  Buffer<T> work;
  Buffer<int> info;
};

template <class T>
Result<Scratch<T>> MakeScratch(int lwork) noexcept {
  Result<Buffer<T>> work = OnDevice<T>(lwork);
  Result<Buffer<int>> info = OnDevice<int>(1);
  if (!work.ok() || !info.ok()) {
    return !work.ok() ? work.status() : info.status();
  }
  return Scratch<T>{std::move(*work), std::move(*info)};
}

// Copies the status word back (which waits for the work) and returns it.
Result<int> Finish(Status called, const Buffer<int>& info) noexcept {
  if (!called.ok()) {
    return called;
  }
  int value = 0;
  const Status copied = ToHost(&value, info.view().data(), 1);
  if (!copied.ok()) {
    return copied;
  }
  return value;
}

Status Negative(int info, const char* routine) noexcept {
  if (info < 0) {
    return Status(ErrorCode::kInternal, routine, "cusolver", info);
  }
  return Status::Ok();
}

template <class T>
constexpr bool kDouble = std::is_same_v<T, double>;

}  // namespace

template <class T>
Status CusolverGetrf(Matrix<T> a, index_t* pivots) noexcept {
  int d[3];
  if (!Fit({a.rows, a.cols, a.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  if (!h.ok()) {
    return h.status();
  }
  int lwork = 0;
  Status s = Status::Ok();
  if constexpr (kDouble<T>) {
    s = FromCusolver(
        cusolverDnDgetrf_bufferSize(*h, d[0], d[1], a.data, d[2], &lwork),
        "getrf_bufferSize");
  } else {
    s = FromCusolver(
        cusolverDnSgetrf_bufferSize(*h, d[0], d[1], a.data, d[2], &lwork),
        "getrf_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  const index_t k = std::min(a.rows, a.cols);
  Result<Buffer<int>> ipiv = OnDevice<int>(k);
  if (!scratch.ok() || !ipiv.ok()) {
    return !scratch.ok() ? scratch.status() : ipiv.status();
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDgetrf(*h, d[0], d[1], a.data, d[2],
                                      scratch->work.view().data(),
                                      ipiv->view().data(),
                                      scratch->info.view().data()),
                     "cusolverDnDgetrf");
  } else {
    s = FromCusolver(cusolverDnSgetrf(*h, d[0], d[1], a.data, d[2],
                                      scratch->work.view().data(),
                                      ipiv->view().data(),
                                      scratch->info.view().data()),
                     "cusolverDnSgetrf");
  }
  Result<int> info = Finish(s, scratch->info);
  if (!info.ok()) {
    return info.status();
  }
  Result<Buffer<int>> host = CreateBuffer<int>(MemorySpace::kHost,
                                               std::max<index_t>(k, 1));
  if (!host.ok()) {
    return host.status();
  }
  s = ToHost(host->view().data(), static_cast<const int*>(ipiv->view().data()),
             k);
  if (!s.ok()) {
    return s;
  }
  for (index_t i = 0; i < k; ++i) {
    pivots[i] = static_cast<index_t>(host->view().data()[i]) - 1;
  }
  return Negative(*info, "getrf");
}

template <class T>
Status CusolverGetrs(Matrix<const T> lu, const index_t* pivots,
                     Matrix<T> b) noexcept {
  int d[4];
  if (!Fit({lu.rows, b.cols, lu.ld, b.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  Result<Buffer<int>> host = CreateBuffer<int>(MemorySpace::kHost,
                                               std::max<index_t>(lu.rows, 1));
  Result<Buffer<int>> ipiv = OnDevice<int>(lu.rows);
  Result<Scratch<T>> scratch = MakeScratch<T>(1);
  if (!h.ok() || !host.ok() || !ipiv.ok() || !scratch.ok()) {
    return !h.ok() ? h.status()
                   : Status(ErrorCode::kAllocation, "getrs scratch");
  }
  for (index_t i = 0; i < lu.rows; ++i) {
    host->view().data()[i] = static_cast<int>(pivots[i] + 1);
  }
  Status s = ToDevice(ipiv->view().data(),
                      static_cast<const int*>(host->view().data()), lu.rows);
  if (!s.ok()) {
    return s;
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDgetrs(*h, CUBLAS_OP_N, d[0], d[1], lu.data,
                                      d[2], ipiv->view().data(), b.data, d[3],
                                      scratch->info.view().data()),
                     "cusolverDnDgetrs");
  } else {
    s = FromCusolver(cusolverDnSgetrs(*h, CUBLAS_OP_N, d[0], d[1], lu.data,
                                      d[2], ipiv->view().data(), b.data, d[3],
                                      scratch->info.view().data()),
                     "cusolverDnSgetrs");
  }
  Result<int> info = Finish(s, scratch->info);
  return info.ok() ? Negative(*info, "getrs") : info.status();
}

template <class T>
Status CusolverPotrf(Matrix<T> a, index_t* failed) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  if (!h.ok()) {
    return h.status();
  }
  const cublasFillMode_t lower = CUBLAS_FILL_MODE_LOWER;
  int lwork = 0;
  Status s = Status::Ok();
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDpotrf_bufferSize(*h, lower, d[0], a.data,
                                                 d[1], &lwork),
                     "potrf_bufferSize");
  } else {
    s = FromCusolver(cusolverDnSpotrf_bufferSize(*h, lower, d[0], a.data,
                                                 d[1], &lwork),
                     "potrf_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  if (!scratch.ok()) {
    return scratch.status();
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDpotrf(*h, lower, d[0], a.data, d[1],
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnDpotrf");
  } else {
    s = FromCusolver(cusolverDnSpotrf(*h, lower, d[0], a.data, d[1],
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnSpotrf");
  }
  Result<int> info = Finish(s, scratch->info);
  if (!info.ok()) {
    return info.status();
  }
  *failed = *info > 0 ? static_cast<index_t>(*info) - 1 : -1;
  return Negative(*info, "potrf");
}

template <class T>
Status CusolverPotrs(Matrix<const T> l, Matrix<T> b) noexcept {
  int d[4];
  if (!Fit({l.rows, b.cols, l.ld, b.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  Result<Scratch<T>> scratch = MakeScratch<T>(1);
  if (!h.ok() || !scratch.ok()) {
    return !h.ok() ? h.status() : scratch.status();
  }
  Status s = Status::Ok();
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDpotrs(*h, CUBLAS_FILL_MODE_LOWER, d[0], d[1],
                                      l.data, d[2], b.data, d[3],
                                      scratch->info.view().data()),
                     "cusolverDnDpotrs");
  } else {
    s = FromCusolver(cusolverDnSpotrs(*h, CUBLAS_FILL_MODE_LOWER, d[0], d[1],
                                      l.data, d[2], b.data, d[3],
                                      scratch->info.view().data()),
                     "cusolverDnSpotrs");
  }
  Result<int> info = Finish(s, scratch->info);
  return info.ok() ? Negative(*info, "potrs") : info.status();
}

template <class T>
Status CusolverGeqrf(Matrix<T> a, T* tau) noexcept {
  int d[3];
  if (!Fit({a.rows, a.cols, a.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  if (!h.ok()) {
    return h.status();
  }
  int lwork = 0;
  Status s = Status::Ok();
  if constexpr (kDouble<T>) {
    s = FromCusolver(
        cusolverDnDgeqrf_bufferSize(*h, d[0], d[1], a.data, d[2], &lwork),
        "geqrf_bufferSize");
  } else {
    s = FromCusolver(
        cusolverDnSgeqrf_bufferSize(*h, d[0], d[1], a.data, d[2], &lwork),
        "geqrf_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  const index_t k = std::min(a.rows, a.cols);
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  Result<Buffer<T>> t = OnDevice<T>(k);
  if (!scratch.ok() || !t.ok()) {
    return !scratch.ok() ? scratch.status() : t.status();
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDgeqrf(*h, d[0], d[1], a.data, d[2],
                                      t->view().data(),
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnDgeqrf");
  } else {
    s = FromCusolver(cusolverDnSgeqrf(*h, d[0], d[1], a.data, d[2],
                                      t->view().data(),
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnSgeqrf");
  }
  Result<int> info = Finish(s, scratch->info);
  if (!info.ok()) {
    return info.status();
  }
  s = ToHost(tau, static_cast<const T*>(t->view().data()), k);
  return s.ok() ? Negative(*info, "geqrf") : s;
}

template <class T>
Status CusolverOrmqr(bool transpose, Matrix<const T> qr, const T* tau,
                     Matrix<T> c) noexcept {
  const index_t k = std::min(qr.rows, qr.cols);
  int d[5];
  if (!Fit({c.rows, c.cols, k, qr.ld, c.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  Result<Buffer<T>> t = OnDevice<T>(k);
  if (!h.ok() || !t.ok()) {
    return !h.ok() ? h.status() : t.status();
  }
  Status s = ToDevice(t->view().data(), tau, k);
  if (!s.ok()) {
    return s;
  }
  const cublasSideMode_t side = CUBLAS_SIDE_LEFT;
  const cublasOperation_t op = transpose ? CUBLAS_OP_T : CUBLAS_OP_N;
  const T* td = t->view().data();
  int lwork = 0;
  if constexpr (kDouble<T>) {
    s = FromCusolver(
        cusolverDnDormqr_bufferSize(*h, side, op, d[0], d[1], d[2], qr.data,
                                    d[3], td, c.data, d[4], &lwork),
        "ormqr_bufferSize");
  } else {
    s = FromCusolver(
        cusolverDnSormqr_bufferSize(*h, side, op, d[0], d[1], d[2], qr.data,
                                    d[3], td, c.data, d[4], &lwork),
        "ormqr_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  if (!scratch.ok()) {
    return scratch.status();
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDormqr(*h, side, op, d[0], d[1], d[2], qr.data,
                                      d[3], td, c.data, d[4],
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnDormqr");
  } else {
    s = FromCusolver(cusolverDnSormqr(*h, side, op, d[0], d[1], d[2], qr.data,
                                      d[3], td, c.data, d[4],
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnSormqr");
  }
  Result<int> info = Finish(s, scratch->info);
  return info.ok() ? Negative(*info, "ormqr") : info.status();
}

template <class T>
Status CusolverGesvd(Matrix<T> a, T* s, Matrix<T> u, Matrix<T> vt,
                     bool* converged) noexcept {
  const bool vectors = u.data != nullptr;
  int d[5];
  if (!Fit({a.rows, a.cols, a.ld, vectors ? u.ld : 1, vectors ? vt.ld : 1},
           d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  if (!h.ok()) {
    return h.status();
  }
  int lwork = 0;
  Status st = Status::Ok();
  if constexpr (kDouble<T>) {
    st = FromCusolver(cusolverDnDgesvd_bufferSize(*h, d[0], d[1], &lwork),
                      "gesvd_bufferSize");
  } else {
    st = FromCusolver(cusolverDnSgesvd_bufferSize(*h, d[0], d[1], &lwork),
                      "gesvd_bufferSize");
  }
  if (!st.ok()) {
    return st;
  }
  const index_t k = std::min(a.rows, a.cols);
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  Result<Buffer<T>> sd = OnDevice<T>(k);
  Result<Buffer<T>> rwork = OnDevice<T>(k);
  if (!scratch.ok() || !sd.ok() || !rwork.ok()) {
    return Status(ErrorCode::kAllocation, "gesvd scratch");
  }
  const signed char job = vectors ? 'S' : 'N';
  T* pu = vectors ? u.data : nullptr;
  T* pvt = vectors ? vt.data : nullptr;
  if constexpr (kDouble<T>) {
    st = FromCusolver(cusolverDnDgesvd(*h, job, job, d[0], d[1], a.data, d[2],
                                       sd->view().data(), pu, d[3], pvt, d[4],
                                       scratch->work.view().data(), lwork,
                                       rwork->view().data(),
                                       scratch->info.view().data()),
                      "cusolverDnDgesvd");
  } else {
    st = FromCusolver(cusolverDnSgesvd(*h, job, job, d[0], d[1], a.data, d[2],
                                       sd->view().data(), pu, d[3], pvt, d[4],
                                       scratch->work.view().data(), lwork,
                                       rwork->view().data(),
                                       scratch->info.view().data()),
                      "cusolverDnSgesvd");
  }
  Result<int> info = Finish(st, scratch->info);
  if (!info.ok()) {
    return info.status();
  }
  st = ToHost(s, static_cast<const T*>(sd->view().data()), k);
  *converged = *info == 0;
  return st.ok() ? Negative(*info, "gesvd") : st;
}

template <class T>
Status CusolverSyevd(bool vectors, Matrix<T> a, T* w,
                     bool* converged) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  Result<cusolverDnHandle_t> h = Handle();
  Result<Buffer<T>> wd = OnDevice<T>(a.rows);
  if (!h.ok() || !wd.ok()) {
    return !h.ok() ? h.status() : wd.status();
  }
  const cusolverEigMode_t jobz =
      vectors ? CUSOLVER_EIG_MODE_VECTOR : CUSOLVER_EIG_MODE_NOVECTOR;
  const cublasFillMode_t lower = CUBLAS_FILL_MODE_LOWER;
  int lwork = 0;
  Status s = Status::Ok();
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDsyevd_bufferSize(*h, jobz, lower, d[0], a.data,
                                                 d[1], wd->view().data(),
                                                 &lwork),
                     "syevd_bufferSize");
  } else {
    s = FromCusolver(cusolverDnSsyevd_bufferSize(*h, jobz, lower, d[0], a.data,
                                                 d[1], wd->view().data(),
                                                 &lwork),
                     "syevd_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Scratch<T>> scratch = MakeScratch<T>(lwork);
  if (!scratch.ok()) {
    return scratch.status();
  }
  if constexpr (kDouble<T>) {
    s = FromCusolver(cusolverDnDsyevd(*h, jobz, lower, d[0], a.data, d[1],
                                      wd->view().data(),
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnDsyevd");
  } else {
    s = FromCusolver(cusolverDnSsyevd(*h, jobz, lower, d[0], a.data, d[1],
                                      wd->view().data(),
                                      scratch->work.view().data(), lwork,
                                      scratch->info.view().data()),
                     "cusolverDnSsyevd");
  }
  Result<int> info = Finish(s, scratch->info);
  if (!info.ok()) {
    return info.status();
  }
  s = ToHost(w, static_cast<const T*>(wd->view().data()), a.rows);
  *converged = *info == 0;
  return s.ok() ? Negative(*info, "syevd") : s;
}

#else  // without the provider

bool CusolverBuilt() noexcept { return false; }

namespace {

Status Unavailable() noexcept {
  return Status(ErrorCode::kUnavailable,
                "the cuSOLVER provider is not built in (IMCE_WITH_CUSOLVER)");
}

}  // namespace

template <class T>
Status CusolverGetrf(Matrix<T> /*a*/, index_t* /*pivots*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverGetrs(Matrix<const T> /*lu*/, const index_t* /*pivots*/,
                     Matrix<T> /*b*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverPotrf(Matrix<T> /*a*/, index_t* /*failed*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverPotrs(Matrix<const T> /*l*/, Matrix<T> /*b*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverGeqrf(Matrix<T> /*a*/, T* /*tau*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverOrmqr(bool /*transpose*/, Matrix<const T> /*qr*/,
                     const T* /*tau*/, Matrix<T> /*c*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverGesvd(Matrix<T> /*a*/, T* /*s*/, Matrix<T> /*u*/,
                     Matrix<T> /*vt*/, bool* /*converged*/) noexcept {
  return Unavailable();
}
template <class T>
Status CusolverSyevd(bool /*vectors*/, Matrix<T> /*a*/, T* /*w*/,
                     bool* /*converged*/) noexcept {
  return Unavailable();
}

#endif

// NOLINTBEGIN(bugprone-macro-parentheses)
#define IMCE_CUSOLVER_INSTANTIATE(T)                                          \
  template Status CusolverGetrf<T>(Matrix<T>, index_t*) noexcept;             \
  template Status CusolverGetrs<T>(Matrix<const T>, const index_t*,           \
                                   Matrix<T>) noexcept;                       \
  template Status CusolverPotrf<T>(Matrix<T>, index_t*) noexcept;             \
  template Status CusolverPotrs<T>(Matrix<const T>, Matrix<T>) noexcept;      \
  template Status CusolverGeqrf<T>(Matrix<T>, T*) noexcept;                   \
  template Status CusolverOrmqr<T>(bool, Matrix<const T>, const T*,           \
                                   Matrix<T>) noexcept;                       \
  template Status CusolverGesvd<T>(Matrix<T>, T*, Matrix<T>, Matrix<T>,       \
                                   bool*) noexcept;                           \
  template Status CusolverSyevd<T>(bool, Matrix<T>, T*, bool*) noexcept;
// NOLINTEND(bugprone-macro-parentheses)

IMCE_CUSOLVER_INSTANTIATE(float)
IMCE_CUSOLVER_INSTANTIATE(double)

#undef IMCE_CUSOLVER_INSTANTIATE

}  // namespace imce::internal_factor
