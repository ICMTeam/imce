// SPDX-License-Identifier: Apache-2.0
// The LAPACK provider of foundation/linalg/factor (CTX-F-FACTOR, ADR 0016).
// In a build with IMCE_WITH_LAPACK each entry calls the LAPACK routine of
// the name in factor_providers.h through the Fortran interface of
// Reference LAPACK 3.x with 32-bit integers (LP64), the hidden lengths of
// character arguments passed by value at the end (the GNU Fortran
// convention, also followed by OpenBLAS and the reference build); extents
// above INT_MAX are refused with ErrorCode::kOverflow. Workspace sizes are
// queried (LWORK = -1) and the workspace allocated on the host. Indices are
// converted between LAPACK's base 1 and IMCE's base 0. Without the
// provider every entry returns ErrorCode::kUnavailable.
#include <cstddef>

#include "factor_providers.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

#ifdef IMCE_WITH_LAPACK
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <type_traits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

// NOLINTBEGIN(readability-identifier-naming)
extern "C" {
void sgetrf_(const int* m, const int* n, float* a, const int* lda, int* ipiv,
             int* info);
void dgetrf_(const int* m, const int* n, double* a, const int* lda,
             int* ipiv, int* info);
void sgetrs_(const char* trans, const int* n, const int* nrhs, const float* a,
             const int* lda, const int* ipiv, float* b, const int* ldb,
             int* info, std::size_t trans_len);
void dgetrs_(const char* trans, const int* n, const int* nrhs,
             const double* a, const int* lda, const int* ipiv, double* b,
             const int* ldb, int* info, std::size_t trans_len);
void spotrf_(const char* uplo, const int* n, float* a, const int* lda,
             int* info, std::size_t uplo_len);
void dpotrf_(const char* uplo, const int* n, double* a, const int* lda,
             int* info, std::size_t uplo_len);
void spotrs_(const char* uplo, const int* n, const int* nrhs, const float* a,
             const int* lda, float* b, const int* ldb, int* info,
             std::size_t uplo_len);
void dpotrs_(const char* uplo, const int* n, const int* nrhs,
             const double* a, const int* lda, double* b, const int* ldb,
             int* info, std::size_t uplo_len);
void ssytrf_(const char* uplo, const int* n, float* a, const int* lda,
             int* ipiv, float* work, const int* lwork, int* info,
             std::size_t uplo_len);
void dsytrf_(const char* uplo, const int* n, double* a, const int* lda,
             int* ipiv, double* work, const int* lwork, int* info,
             std::size_t uplo_len);
void ssytrs_(const char* uplo, const int* n, const int* nrhs, const float* a,
             const int* lda, const int* ipiv, float* b, const int* ldb,
             int* info, std::size_t uplo_len);
void dsytrs_(const char* uplo, const int* n, const int* nrhs,
             const double* a, const int* lda, const int* ipiv, double* b,
             const int* ldb, int* info, std::size_t uplo_len);
void sgeqrf_(const int* m, const int* n, float* a, const int* lda, float* tau,
             float* work, const int* lwork, int* info);
void dgeqrf_(const int* m, const int* n, double* a, const int* lda,
             double* tau, double* work, const int* lwork, int* info);
void sgeqp3_(const int* m, const int* n, float* a, const int* lda, int* jpvt,
             float* tau, float* work, const int* lwork, int* info);
void dgeqp3_(const int* m, const int* n, double* a, const int* lda, int* jpvt,
             double* tau, double* work, const int* lwork, int* info);
void sormqr_(const char* side, const char* trans, const int* m, const int* n,
             const int* k, const float* a, const int* lda, const float* tau,
             float* c, const int* ldc, float* work, const int* lwork,
             int* info, std::size_t side_len, std::size_t trans_len);
void dormqr_(const char* side, const char* trans, const int* m, const int* n,
             const int* k, const double* a, const int* lda, const double* tau,
             double* c, const int* ldc, double* work, const int* lwork,
             int* info, std::size_t side_len, std::size_t trans_len);
void sgesvd_(const char* jobu, const char* jobvt, const int* m, const int* n,
             float* a, const int* lda, float* s, float* u, const int* ldu,
             float* vt, const int* ldvt, float* work, const int* lwork,
             int* info, std::size_t jobu_len, std::size_t jobvt_len);
void dgesvd_(const char* jobu, const char* jobvt, const int* m, const int* n,
             double* a, const int* lda, double* s, double* u, const int* ldu,
             double* vt, const int* ldvt, double* work, const int* lwork,
             int* info, std::size_t jobu_len, std::size_t jobvt_len);
void ssyev_(const char* jobz, const char* uplo, const int* n, float* a,
            const int* lda, float* w, float* work, const int* lwork,
            int* info, std::size_t jobz_len, std::size_t uplo_len);
void dsyev_(const char* jobz, const char* uplo, const int* n, double* a,
            const int* lda, double* w, double* work, const int* lwork,
            int* info, std::size_t jobz_len, std::size_t uplo_len);
void sgeev_(const char* jobvl, const char* jobvr, const int* n, float* a,
            const int* lda, float* wr, float* wi, float* vl, const int* ldvl,
            float* vr, const int* ldvr, float* work, const int* lwork,
            int* info, std::size_t jobvl_len, std::size_t jobvr_len);
void dgeev_(const char* jobvl, const char* jobvr, const int* n, double* a,
            const int* lda, double* wr, double* wi, double* vl,
            const int* ldvl, double* vr, const int* ldvr, double* work,
            const int* lwork, int* info, std::size_t jobvl_len,
            std::size_t jobvr_len);
}
// NOLINTEND(readability-identifier-naming)
#endif

namespace imce::internal_factor {

#ifdef IMCE_WITH_LAPACK

bool LapackBuilt() noexcept { return true; }

namespace {

constexpr std::size_t kOne = 1;

Status TooLarge() noexcept {
  return Status(ErrorCode::kOverflow,
                "an extent is above the 32-bit integers of LAPACK");
}

// Converts extents to LAPACK integers; false when one exceeds INT_MAX.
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

Status Info(int info, const char* routine) noexcept {
  if (info < 0) {
    return Status(ErrorCode::kInternal, routine, "lapack", info);
  }
  return Status::Ok();
}

// A host workspace of the size a query returned (at least 1).
template <class T>
Result<Buffer<T>> Workspace(T query) noexcept {
  const double size = std::max(1.0, std::ceil(static_cast<double>(query)));
  if (size > static_cast<double>(INT_MAX)) {
    return TooLarge();
  }
  return CreateBuffer<T>(MemorySpace::kHost, static_cast<index_t>(size));
}

// A host array of n LAPACK integers.
Result<Buffer<int>> Ints(index_t n) noexcept {
  return CreateBuffer<int>(MemorySpace::kHost, std::max<index_t>(n, 1));
}

template <class T>
constexpr bool kDouble = std::is_same_v<T, double>;

}  // namespace

template <class T>
Status LapackGetrf(Matrix<T> a, index_t* pivots) noexcept {
  int d[3];
  if (!Fit({a.rows, a.cols, a.ld}, d)) {
    return TooLarge();
  }
  Result<Buffer<int>> ipiv = Ints(a.rows);
  if (!ipiv.ok()) {
    return ipiv.status();
  }
  int* p = ipiv->view().data();
  int info = 0;
  if constexpr (kDouble<T>) {
    dgetrf_(&d[0], &d[1], a.data, &d[2], p, &info);
  } else {
    sgetrf_(&d[0], &d[1], a.data, &d[2], p, &info);
  }
  for (index_t k = 0; k < std::min(a.rows, a.cols); ++k) {
    pivots[k] = p[k] - 1;
  }
  return Info(info, "xGETRF");
}

template <class T>
Status LapackGetrs(Matrix<const T> lu, const index_t* pivots,
                   Matrix<T> b) noexcept {
  int d[4];
  if (!Fit({lu.rows, b.cols, lu.ld, b.ld}, d)) {
    return TooLarge();
  }
  Result<Buffer<int>> ipiv = Ints(lu.rows);
  if (!ipiv.ok()) {
    return ipiv.status();
  }
  int* p = ipiv->view().data();
  for (index_t k = 0; k < lu.rows; ++k) {
    p[k] = static_cast<int>(pivots[k] + 1);
  }
  int info = 0;
  if constexpr (kDouble<T>) {
    dgetrs_("N", &d[0], &d[1], lu.data, &d[2], p, b.data, &d[3], &info, kOne);
  } else {
    sgetrs_("N", &d[0], &d[1], lu.data, &d[2], p, b.data, &d[3], &info, kOne);
  }
  return Info(info, "xGETRS");
}

template <class T>
Status LapackPotrf(Matrix<T> a, index_t* failed) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  int info = 0;
  if constexpr (kDouble<T>) {
    dpotrf_("L", &d[0], a.data, &d[1], &info, kOne);
  } else {
    spotrf_("L", &d[0], a.data, &d[1], &info, kOne);
  }
  *failed = info > 0 ? static_cast<index_t>(info) - 1 : -1;
  return Info(info, "xPOTRF");
}

template <class T>
Status LapackPotrs(Matrix<const T> l, Matrix<T> b) noexcept {
  int d[4];
  if (!Fit({l.rows, b.cols, l.ld, b.ld}, d)) {
    return TooLarge();
  }
  int info = 0;
  if constexpr (kDouble<T>) {
    dpotrs_("L", &d[0], &d[1], l.data, &d[2], b.data, &d[3], &info, kOne);
  } else {
    spotrs_("L", &d[0], &d[1], l.data, &d[2], b.data, &d[3], &info, kOne);
  }
  return Info(info, "xPOTRS");
}

template <class T>
Status LapackSytrf(Matrix<T> a, index_t* pivots) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  Result<Buffer<int>> ipiv = Ints(a.rows);
  if (!ipiv.ok()) {
    return ipiv.status();
  }
  int* p = ipiv->view().data();
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dsytrf_("L", &d[0], a.data, &d[1], p, &query, &lwork, &info, kOne);
  } else {
    ssytrf_("L", &d[0], a.data, &d[1], p, &query, &lwork, &info, kOne);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dsytrf_("L", &d[0], a.data, &d[1], p, work->view().data(), &lwork, &info,
            kOne);
  } else {
    ssytrf_("L", &d[0], a.data, &d[1], p, work->view().data(), &lwork, &info,
            kOne);
  }
  for (index_t k = 0; k < a.rows; ++k) {  // base 1 to base 0
    pivots[k] = p[k] > 0 ? static_cast<index_t>(p[k]) - 1 : p[k];
  }
  return Info(info, "xSYTRF");
}

template <class T>
Status LapackSytrs(Matrix<const T> ldl, const index_t* pivots,
                   Matrix<T> b) noexcept {
  int d[4];
  if (!Fit({ldl.rows, b.cols, ldl.ld, b.ld}, d)) {
    return TooLarge();
  }
  Result<Buffer<int>> ipiv = Ints(ldl.rows);
  if (!ipiv.ok()) {
    return ipiv.status();
  }
  int* p = ipiv->view().data();
  for (index_t k = 0; k < ldl.rows; ++k) {
    p[k] = static_cast<int>(pivots[k] >= 0 ? pivots[k] + 1 : pivots[k]);
  }
  int info = 0;
  if constexpr (kDouble<T>) {
    dsytrs_("L", &d[0], &d[1], ldl.data, &d[2], p, b.data, &d[3], &info,
            kOne);
  } else {
    ssytrs_("L", &d[0], &d[1], ldl.data, &d[2], p, b.data, &d[3], &info,
            kOne);
  }
  return Info(info, "xSYTRS");
}

template <class T>
Status LapackGeqrf(Matrix<T> a, T* tau) noexcept {
  int d[3];
  if (!Fit({a.rows, a.cols, a.ld}, d)) {
    return TooLarge();
  }
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dgeqrf_(&d[0], &d[1], a.data, &d[2], tau, &query, &lwork, &info);
  } else {
    sgeqrf_(&d[0], &d[1], a.data, &d[2], tau, &query, &lwork, &info);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dgeqrf_(&d[0], &d[1], a.data, &d[2], tau, work->view().data(), &lwork,
            &info);
  } else {
    sgeqrf_(&d[0], &d[1], a.data, &d[2], tau, work->view().data(), &lwork,
            &info);
  }
  return Info(info, "xGEQRF");
}

template <class T>
Status LapackGeqp3(Matrix<T> a, index_t* permutation, T* tau) noexcept {
  int d[3];
  if (!Fit({a.rows, a.cols, a.ld}, d)) {
    return TooLarge();
  }
  Result<Buffer<int>> jpvt = Ints(a.cols);
  if (!jpvt.ok()) {
    return jpvt.status();
  }
  int* p = jpvt->view().data();  // zero: every column free
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dgeqp3_(&d[0], &d[1], a.data, &d[2], p, tau, &query, &lwork, &info);
  } else {
    sgeqp3_(&d[0], &d[1], a.data, &d[2], p, tau, &query, &lwork, &info);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dgeqp3_(&d[0], &d[1], a.data, &d[2], p, tau, work->view().data(), &lwork,
            &info);
  } else {
    sgeqp3_(&d[0], &d[1], a.data, &d[2], p, tau, work->view().data(), &lwork,
            &info);
  }
  for (index_t j = 0; j < a.cols; ++j) {
    permutation[j] = static_cast<index_t>(p[j]) - 1;
  }
  return Info(info, "xGEQP3");
}

template <class T>
Status LapackOrmqr(bool transpose, Matrix<const T> qr, const T* tau,
                   Matrix<T> c) noexcept {
  int d[5];
  const index_t k = std::min(qr.rows, qr.cols);
  if (!Fit({c.rows, c.cols, k, qr.ld, c.ld}, d)) {
    return TooLarge();
  }
  const char* trans = transpose ? "T" : "N";
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dormqr_("L", trans, &d[0], &d[1], &d[2], qr.data, &d[3], tau, c.data,
            &d[4], &query, &lwork, &info, kOne, kOne);
  } else {
    sormqr_("L", trans, &d[0], &d[1], &d[2], qr.data, &d[3], tau, c.data,
            &d[4], &query, &lwork, &info, kOne, kOne);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dormqr_("L", trans, &d[0], &d[1], &d[2], qr.data, &d[3], tau, c.data,
            &d[4], work->view().data(), &lwork, &info, kOne, kOne);
  } else {
    sormqr_("L", trans, &d[0], &d[1], &d[2], qr.data, &d[3], tau, c.data,
            &d[4], work->view().data(), &lwork, &info, kOne, kOne);
  }
  return Info(info, "xORMQR");
}

template <class T>
Status LapackGesvd(Matrix<T> a, T* s, Matrix<T> u, Matrix<T> vt,
                   bool* converged) noexcept {
  const bool vectors = u.data != nullptr;
  int d[5];
  if (!Fit({a.rows, a.cols, a.ld, vectors ? u.ld : 1, vectors ? vt.ld : 1},
           d)) {
    return TooLarge();
  }
  const char* job = vectors ? "S" : "N";
  T unused = 0;
  T* pu = vectors ? u.data : &unused;
  T* pvt = vectors ? vt.data : &unused;
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dgesvd_(job, job, &d[0], &d[1], a.data, &d[2], s, pu, &d[3], pvt, &d[4],
            &query, &lwork, &info, kOne, kOne);
  } else {
    sgesvd_(job, job, &d[0], &d[1], a.data, &d[2], s, pu, &d[3], pvt, &d[4],
            &query, &lwork, &info, kOne, kOne);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dgesvd_(job, job, &d[0], &d[1], a.data, &d[2], s, pu, &d[3], pvt, &d[4],
            work->view().data(), &lwork, &info, kOne, kOne);
  } else {
    sgesvd_(job, job, &d[0], &d[1], a.data, &d[2], s, pu, &d[3], pvt, &d[4],
            work->view().data(), &lwork, &info, kOne, kOne);
  }
  *converged = info == 0;
  return Info(info, "xGESVD");
}

template <class T>
Status LapackSyev(bool vectors, Matrix<T> a, T* w, bool* converged) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  const char* jobz = vectors ? "V" : "N";
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dsyev_(jobz, "L", &d[0], a.data, &d[1], w, &query, &lwork, &info, kOne,
           kOne);
  } else {
    ssyev_(jobz, "L", &d[0], a.data, &d[1], w, &query, &lwork, &info, kOne,
           kOne);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dsyev_(jobz, "L", &d[0], a.data, &d[1], w, work->view().data(), &lwork,
           &info, kOne, kOne);
  } else {
    ssyev_(jobz, "L", &d[0], a.data, &d[1], w, work->view().data(), &lwork,
           &info, kOne, kOne);
  }
  *converged = info == 0;
  return Info(info, "xSYEV");
}

template <class T>
Status LapackGeev(Matrix<T> a, T* wr, T* wi, bool* converged) noexcept {
  int d[2];
  if (!Fit({a.rows, a.ld}, d)) {
    return TooLarge();
  }
  const int one = 1;
  T unused = 0;
  int info = 0;
  int lwork = -1;
  T query = 0;
  if constexpr (kDouble<T>) {
    dgeev_("N", "N", &d[0], a.data, &d[1], wr, wi, &unused, &one, &unused,
           &one, &query, &lwork, &info, kOne, kOne);
  } else {
    sgeev_("N", "N", &d[0], a.data, &d[1], wr, wi, &unused, &one, &unused,
           &one, &query, &lwork, &info, kOne, kOne);
  }
  Result<Buffer<T>> work = Workspace(query);
  if (!work.ok()) {
    return work.status();
  }
  lwork = static_cast<int>(work->size());
  if constexpr (kDouble<T>) {
    dgeev_("N", "N", &d[0], a.data, &d[1], wr, wi, &unused, &one, &unused,
           &one, work->view().data(), &lwork, &info, kOne, kOne);
  } else {
    sgeev_("N", "N", &d[0], a.data, &d[1], wr, wi, &unused, &one, &unused,
           &one, work->view().data(), &lwork, &info, kOne, kOne);
  }
  *converged = info == 0;
  return Info(info, "xGEEV");
}

#else  // without the provider

bool LapackBuilt() noexcept { return false; }

namespace {

Status Unavailable() noexcept {
  return Status(ErrorCode::kUnavailable,
                "the LAPACK provider is not built in (IMCE_WITH_LAPACK)");
}

}  // namespace

template <class T>
Status LapackGetrf(Matrix<T> /*a*/, index_t* /*pivots*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackGetrs(Matrix<const T> /*lu*/, const index_t* /*pivots*/,
                   Matrix<T> /*b*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackPotrf(Matrix<T> /*a*/, index_t* /*failed*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackPotrs(Matrix<const T> /*l*/, Matrix<T> /*b*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackSytrf(Matrix<T> /*a*/, index_t* /*pivots*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackSytrs(Matrix<const T> /*ldl*/, const index_t* /*pivots*/,
                   Matrix<T> /*b*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackGeqrf(Matrix<T> /*a*/, T* /*tau*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackGeqp3(Matrix<T> /*a*/, index_t* /*permutation*/,
                   T* /*tau*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackOrmqr(bool /*transpose*/, Matrix<const T> /*qr*/,
                   const T* /*tau*/, Matrix<T> /*c*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackGesvd(Matrix<T> /*a*/, T* /*s*/, Matrix<T> /*u*/,
                   Matrix<T> /*vt*/, bool* /*converged*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackSyev(bool /*vectors*/, Matrix<T> /*a*/, T* /*w*/,
                  bool* /*converged*/) noexcept {
  return Unavailable();
}
template <class T>
Status LapackGeev(Matrix<T> /*a*/, T* /*wr*/, T* /*wi*/,
                  bool* /*converged*/) noexcept {
  return Unavailable();
}

#endif

// NOLINTBEGIN(bugprone-macro-parentheses)
#define IMCE_LAPACK_INSTANTIATE(T)                                            \
  template Status LapackGetrf<T>(Matrix<T>, index_t*) noexcept;               \
  template Status LapackGetrs<T>(Matrix<const T>, const index_t*,             \
                                 Matrix<T>) noexcept;                         \
  template Status LapackPotrf<T>(Matrix<T>, index_t*) noexcept;               \
  template Status LapackPotrs<T>(Matrix<const T>, Matrix<T>) noexcept;        \
  template Status LapackSytrf<T>(Matrix<T>, index_t*) noexcept;               \
  template Status LapackSytrs<T>(Matrix<const T>, const index_t*,             \
                                 Matrix<T>) noexcept;                         \
  template Status LapackGeqrf<T>(Matrix<T>, T*) noexcept;                     \
  template Status LapackGeqp3<T>(Matrix<T>, index_t*, T*) noexcept;           \
  template Status LapackOrmqr<T>(bool, Matrix<const T>, const T*,             \
                                 Matrix<T>) noexcept;                         \
  template Status LapackGesvd<T>(Matrix<T>, T*, Matrix<T>, Matrix<T>,         \
                                 bool*) noexcept;                             \
  template Status LapackSyev<T>(bool, Matrix<T>, T*, bool*) noexcept;         \
  template Status LapackGeev<T>(Matrix<T>, T*, T*, bool*) noexcept;
// NOLINTEND(bugprone-macro-parentheses)

IMCE_LAPACK_INSTANTIATE(float)
IMCE_LAPACK_INSTANTIATE(double)

#undef IMCE_LAPACK_INSTANTIATE

}  // namespace imce::internal_factor
