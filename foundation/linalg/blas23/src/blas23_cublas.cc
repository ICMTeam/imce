// SPDX-License-Identifier: Apache-2.0
// The cuBLAS provider of foundation/linalg/blas23 (CTX-F-BLAS23, ADR 0016)
// and the selection of the provider. In a build with IMCE_WITH_CUBLAS each
// entry calls the cuBLAS routine of the same name through its
// 64-bit-index entry (cuBLAS 12 and later), with the scalars passed from
// host memory, on the default stream (where ParallelFor launches), so the
// call may return before the work completes. Each host thread creates its
// own cuBLAS handle on first use and keeps it for the life of the thread
// (it is never destroyed, so that no destruction runs after the CUDA
// context is torn down at exit). Without the provider every entry returns
// ErrorCode::kUnavailable; the routines call them only after their checks,
// for device operands, when UseCublas() holds.
#include <atomic>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"

#ifdef IMCE_WITH_CUBLAS
#include <cuComplex.h>
// clang-format off
// cublas_v2.h first: it defines CUBLASAPI, without which CUDA 12's
// cublas_api.h refuses to compile.
#include <cublas_v2.h>  // IWYU pragma: keep
#include <cublas_api.h>
// clang-format on

#include <cstdint>
#include <type_traits>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/runtime/parallel.h"
#endif

namespace imce {
namespace {

#ifdef IMCE_WITH_CUBLAS
constexpr bool kCublasBuilt = true;
#else
constexpr bool kCublasBuilt = false;
#endif

// The selected provider; cuBLAS by default when it is built in.
std::atomic<BlasProvider> selected{kCublasBuilt ? BlasProvider::kCublas
                                                : BlasProvider::kImce};

}  // namespace

bool BlasProviderBuilt(BlasProvider provider) noexcept {
  return provider == BlasProvider::kImce ||
         (provider == BlasProvider::kCublas && kCublasBuilt);
}

Status SelectBlasProvider(BlasProvider provider) noexcept {
  if (provider != BlasProvider::kImce && provider != BlasProvider::kCublas) {
    return Status(ErrorCode::kInvalidArgument,
                  "a BLAS provider outside the enumerators");
  }
  if (!BlasProviderBuilt(provider)) {
    return Status(ErrorCode::kUnavailable,
                  "the BLAS provider is not built in (IMCE_WITH_CUBLAS)");
  }
  selected.store(provider);
  return Status::Ok();
}

BlasProvider SelectedBlasProvider() noexcept { return selected.load(); }

}  // namespace imce

namespace imce::internal_blas {

bool UseCublas(MemorySpace space) noexcept {
  return kCublasBuilt && space == MemorySpace::kDevice &&
         SelectedBlasProvider() == BlasProvider::kCublas;
}

namespace {

#ifdef IMCE_WITH_CUBLAS

Status CublasStatus(cublasStatus_t status) noexcept {
  if (status == CUBLAS_STATUS_SUCCESS) {
    return Status::Ok();
  }
  const ErrorCode code = status == CUBLAS_STATUS_ALLOC_FAILED
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, cublasGetStatusString(status), "cublas",
                static_cast<std::int64_t>(status));
}

// The cuBLAS handle of the calling thread, created on first use.
Result<cublasHandle_t> Handle() noexcept {
  thread_local cublasHandle_t handle = nullptr;
  if (handle == nullptr) {
    cublasHandle_t made = nullptr;
    const Status status = CublasStatus(cublasCreate(&made));
    if (!status.ok()) {
      return status;
    }
    handle = made;
  }
  return handle;
}

// Runs `call(handle)` after taking an error left by earlier device work.
template <class Call>
Status Run(const Call& call) noexcept {
  Status status = internal_parallel::TakeLastError();
  if (!status.ok()) {
    return status;
  }
  const Result<cublasHandle_t> handle = Handle();
  if (!handle.ok()) {
    return handle.status();
  }
  return CublasStatus(call(*handle));
}

// The cuBLAS type of an element: Complex<float> is stored as cuComplex
// (two floats, real part first), Complex<double> as cuDoubleComplex.
template <class T>
struct NativeOf {
  using type = T;
};
template <>
struct NativeOf<Complex<float>> {
  using type = cuComplex;
};
template <>
struct NativeOf<Complex<double>> {
  using type = cuDoubleComplex;
};
static_assert(sizeof(Complex<float>) == sizeof(cuComplex));
static_assert(sizeof(Complex<double>) == sizeof(cuDoubleComplex));

template <class T>
auto* Native(T* pointer) noexcept {
  using Element = typename NativeOf<std::remove_const_t<T>>::type;
  if constexpr (std::is_const_v<T>) {
    return reinterpret_cast<const Element*>(pointer);
  } else {
    return reinterpret_cast<Element*>(pointer);
  }
}

// The cuBLAS routine for T among its S, D, C and Z variants.
template <class T, class S, class D, class C, class Z>
auto Choose(S s, D d, C c, Z z) noexcept {
  if constexpr (std::is_same_v<T, float>) {
    return s;
  } else if constexpr (std::is_same_v<T, double>) {
    return d;
  } else if constexpr (std::is_same_v<T, Complex<float>>) {
    return c;
  } else {
    return z;
  }
}

cublasOperation_t Op(Transpose trans) noexcept {
  switch (trans) {
    case Transpose::kNo:
      return CUBLAS_OP_N;
    case Transpose::kTranspose:
      return CUBLAS_OP_T;
    case Transpose::kConjugateTranspose:
      return CUBLAS_OP_C;
  }
  return CUBLAS_OP_N;
}

cublasFillMode_t Fill(Triangle triangle) noexcept {
  return triangle == Triangle::kUpper ? CUBLAS_FILL_MODE_UPPER
                                      : CUBLAS_FILL_MODE_LOWER;
}

cublasDiagType_t Diag(Diagonal diagonal) noexcept {
  return diagonal == Diagonal::kUnit ? CUBLAS_DIAG_UNIT : CUBLAS_DIAG_NON_UNIT;
}

cublasSideMode_t SideOf(Side side) noexcept {
  return side == Side::kLeft ? CUBLAS_SIDE_LEFT : CUBLAS_SIDE_RIGHT;
}

#else

// Uses its arguments, so that the entries of a build without the provider
// keep their parameter names.
template <class... Arguments>
Status Unavailable(const Arguments&... /*arguments*/) noexcept {
  return Status(ErrorCode::kUnavailable,
                "the cuBLAS provider is not built in (IMCE_WITH_CUBLAS)");
}

#endif

}  // namespace

#ifdef IMCE_WITH_CUBLAS
#define IMCE_BLAS_CUBLAS(call, ...) \
  return Run([&](cublasHandle_t handle) { return call; })
#else
#define IMCE_BLAS_CUBLAS(call, ...) return Unavailable(__VA_ARGS__)
#endif

template <class T>
Status CublasGemv(Transpose trans, Matrix<const T> a, Vector<const T> x,
                  T alpha, T beta, Vector<T> y) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSgemv_64, cublasDgemv_64, cublasCgemv_64, cublasZgemv_64)(
          handle, Op(trans), a.rows, a.cols, Native(&alpha), Native(a.data),
          a.ld, Native(x.data), x.inc, Native(&beta), Native(y.data), y.inc),
      trans, a, x, alpha, beta, y);
}

template <class T>
Status CublasGbmv(Transpose trans, index_t m, index_t kl, index_t ku,
                  Matrix<const T> a, Vector<const T> x, T alpha, T beta,
                  Vector<T> y) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSgbmv_64, cublasDgbmv_64, cublasCgbmv_64, cublasZgbmv_64)(
          handle, Op(trans), m, a.cols, kl, ku, Native(&alpha), Native(a.data),
          a.ld, Native(x.data), x.inc, Native(&beta), Native(y.data), y.inc),
      trans, m, kl, ku, a, x, alpha, beta, y);
}

template <class T>
Status CublasSymv(Triangle triangle, Matrix<const T> a, Vector<const T> x,
                  T alpha, T beta, Vector<T> y) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsymv_64, cublasDsymv_64, cublasChemv_64, cublasZhemv_64)(
          handle, Fill(triangle), y.size, Native(&alpha), Native(a.data), a.ld,
          Native(x.data), x.inc, Native(&beta), Native(y.data), y.inc),
      triangle, a, x, alpha, beta, y);
}

template <class T>
Status CublasSbmv(Triangle triangle, index_t k, Matrix<const T> a,
                  Vector<const T> x, T alpha, T beta, Vector<T> y) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsbmv_64, cublasDsbmv_64, cublasChbmv_64, cublasZhbmv_64)(
          handle, Fill(triangle), y.size, k, Native(&alpha), Native(a.data),
          a.ld, Native(x.data), x.inc, Native(&beta), Native(y.data), y.inc),
      triangle, k, a, x, alpha, beta, y);
}

template <class T>
Status CublasSpmv(Triangle triangle, const T* ap, Vector<const T> x, T alpha,
                  T beta, Vector<T> y) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSspmv_64, cublasDspmv_64, cublasChpmv_64, cublasZhpmv_64)(
          handle, Fill(triangle), y.size, Native(&alpha), Native(ap),
          Native(x.data), x.inc, Native(&beta), Native(y.data), y.inc),
      triangle, ap, x, alpha, beta, y);
}

template <class T>
Status CublasTrmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, Matrix<const T> a, Vector<T> x) noexcept {
  IMCE_BLAS_CUBLAS((solve ? Choose<T>(cublasStrsv_64, cublasDtrsv_64,
                                      cublasCtrsv_64, cublasZtrsv_64)
                          : Choose<T>(cublasStrmv_64, cublasDtrmv_64,
                                      cublasCtrmv_64, cublasZtrmv_64))(
                       handle, Fill(triangle), Op(trans), Diag(diagonal),
                       x.size, Native(a.data), a.ld, Native(x.data), x.inc),
                   solve, triangle, trans, diagonal, a, x);
}

template <class T>
Status CublasTbmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, index_t k, Matrix<const T> a,
                  Vector<T> x) noexcept {
  IMCE_BLAS_CUBLAS((solve ? Choose<T>(cublasStbsv_64, cublasDtbsv_64,
                                      cublasCtbsv_64, cublasZtbsv_64)
                          : Choose<T>(cublasStbmv_64, cublasDtbmv_64,
                                      cublasCtbmv_64, cublasZtbmv_64))(
                       handle, Fill(triangle), Op(trans), Diag(diagonal),
                       x.size, k, Native(a.data), a.ld, Native(x.data), x.inc),
                   solve, triangle, trans, diagonal, k, a, x);
}

template <class T>
Status CublasTpmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, const T* ap, Vector<T> x) noexcept {
  IMCE_BLAS_CUBLAS((solve ? Choose<T>(cublasStpsv_64, cublasDtpsv_64,
                                      cublasCtpsv_64, cublasZtpsv_64)
                          : Choose<T>(cublasStpmv_64, cublasDtpmv_64,
                                      cublasCtpmv_64, cublasZtpmv_64))(
                       handle, Fill(triangle), Op(trans), Diag(diagonal),
                       x.size, Native(ap), Native(x.data), x.inc),
                   solve, triangle, trans, diagonal, ap, x);
}

template <class T>
Status CublasGer(bool conjugate, T alpha, Vector<const T> x, Vector<const T> y,
                 Matrix<T> a) noexcept {
  IMCE_BLAS_CUBLAS(Choose<T>(cublasSger_64, cublasDger_64,
                             conjugate ? cublasCgerc_64 : cublasCgeru_64,
                             conjugate ? cublasZgerc_64 : cublasZgeru_64)(
                       handle, a.rows, a.cols, Native(&alpha), Native(x.data),
                       x.inc, Native(y.data), y.inc, Native(a.data), a.ld),
                   conjugate, alpha, x, y, a);
}

template <class T>
Status CublasSyr(Triangle triangle, BlasReal<T> alpha, Vector<const T> x,
                 Matrix<T> a) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsyr_64, cublasDsyr_64, cublasCher_64, cublasZher_64)(
          handle, Fill(triangle), x.size, &alpha, Native(x.data), x.inc,
          Native(a.data), a.ld),
      triangle, alpha, x, a);
}

template <class T>
Status CublasSpr(Triangle triangle, BlasReal<T> alpha, Vector<const T> x,
                 T* ap) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSspr_64, cublasDspr_64, cublasChpr_64, cublasZhpr_64)(
          handle, Fill(triangle), x.size, &alpha, Native(x.data), x.inc,
          Native(ap)),
      triangle, alpha, x, ap);
}

template <class T>
Status CublasSyr2(Triangle triangle, T alpha, Vector<const T> x,
                  Vector<const T> y, Matrix<T> a) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsyr2_64, cublasDsyr2_64, cublasCher2_64, cublasZher2_64)(
          handle, Fill(triangle), x.size, Native(&alpha), Native(x.data), x.inc,
          Native(y.data), y.inc, Native(a.data), a.ld),
      triangle, alpha, x, y, a);
}

template <class T>
Status CublasSpr2(Triangle triangle, T alpha, Vector<const T> x,
                  Vector<const T> y, T* ap) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSspr2_64, cublasDspr2_64, cublasChpr2_64, cublasZhpr2_64)(
          handle, Fill(triangle), x.size, Native(&alpha), Native(x.data), x.inc,
          Native(y.data), y.inc, Native(ap)),
      triangle, alpha, x, y, ap);
}

template <class T>
Status CublasGemm(Transpose trans_a, Transpose trans_b, index_t k, T alpha,
                  Matrix<const T> a, Matrix<const T> b, T beta,
                  Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSgemm_64, cublasDgemm_64, cublasCgemm_64, cublasZgemm_64)(
          handle, Op(trans_a), Op(trans_b), c.rows, c.cols, k, Native(&alpha),
          Native(a.data), a.ld, Native(b.data), b.ld, Native(&beta),
          Native(c.data), c.ld),
      trans_a, trans_b, k, alpha, a, b, beta, c);
}

template <class T>
Status CublasSymm(bool hermitian, Side side, Triangle triangle, T alpha,
                  Matrix<const T> a, Matrix<const T> b, T beta,
                  Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(Choose<T>(cublasSsymm_64, cublasDsymm_64,
                             hermitian ? cublasChemm_64 : cublasCsymm_64,
                             hermitian ? cublasZhemm_64 : cublasZsymm_64)(
                       handle, SideOf(side), Fill(triangle), c.rows, c.cols,
                       Native(&alpha), Native(a.data), a.ld, Native(b.data),
                       b.ld, Native(&beta), Native(c.data), c.ld),
                   hermitian, side, triangle, alpha, a, b, beta, c);
}

template <class T>
Status CublasSyrk(Triangle triangle, Transpose trans, index_t k, T alpha,
                  Matrix<const T> a, T beta, Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsyrk_64, cublasDsyrk_64, cublasCsyrk_64, cublasZsyrk_64)(
          handle, Fill(triangle), Op(trans), c.rows, k, Native(&alpha),
          Native(a.data), a.ld, Native(&beta), Native(c.data), c.ld),
      triangle, trans, k, alpha, a, beta, c);
}

template <class T>
Status CublasHerk(Triangle triangle, Transpose trans, index_t k,
                  BlasReal<T> alpha, Matrix<const T> a, BlasReal<T> beta,
                  Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasSsyrk_64, cublasDsyrk_64, cublasCherk_64, cublasZherk_64)(
          handle, Fill(triangle), Op(trans), c.rows, k, &alpha, Native(a.data),
          a.ld, &beta, Native(c.data), c.ld),
      triangle, trans, k, alpha, a, beta, c);
}

template <class T>
Status CublasSyr2k(Triangle triangle, Transpose trans, index_t k, T alpha,
                   Matrix<const T> a, Matrix<const T> b, T beta,
                   Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(Choose<T>(cublasSsyr2k_64, cublasDsyr2k_64, cublasCsyr2k_64,
                             cublasZsyr2k_64)(
                       handle, Fill(triangle), Op(trans), c.rows, k,
                       Native(&alpha), Native(a.data), a.ld, Native(b.data),
                       b.ld, Native(&beta), Native(c.data), c.ld),
                   triangle, trans, k, alpha, a, b, beta, c);
}

template <class T>
Status CublasHer2k(Triangle triangle, Transpose trans, index_t k, T alpha,
                   Matrix<const T> a, Matrix<const T> b, BlasReal<T> beta,
                   Matrix<T> c) noexcept {
  IMCE_BLAS_CUBLAS(Choose<T>(cublasSsyr2k_64, cublasDsyr2k_64, cublasCher2k_64,
                             cublasZher2k_64)(
                       handle, Fill(triangle), Op(trans), c.rows, k,
                       Native(&alpha), Native(a.data), a.ld, Native(b.data),
                       b.ld, &beta, Native(c.data), c.ld),
                   triangle, trans, k, alpha, a, b, beta, c);
}

template <class T>
Status CublasTrmm(bool solve, Side side, Triangle triangle, Transpose trans,
                  Diagonal diagonal, T alpha, Matrix<const T> a,
                  Matrix<T> b) noexcept {
#ifdef IMCE_WITH_CUBLAS
  if (solve) {
    IMCE_BLAS_CUBLAS(Choose<T>(cublasStrsm_64, cublasDtrsm_64, cublasCtrsm_64,
                               cublasZtrsm_64)(
        handle, SideOf(side), Fill(triangle), Op(trans), Diag(diagonal), b.rows,
        b.cols, Native(&alpha), Native(a.data), a.ld, Native(b.data), b.ld));
  }
  // cuBLAS's xTRMM writes C = alpha op(A) B; C = B is the in-place form.
  IMCE_BLAS_CUBLAS(
      Choose<T>(cublasStrmm_64, cublasDtrmm_64, cublasCtrmm_64, cublasZtrmm_64)(
          handle, SideOf(side), Fill(triangle), Op(trans), Diag(diagonal),
          b.rows, b.cols, Native(&alpha), Native(a.data), a.ld, Native(b.data),
          b.ld, Native(b.data), b.ld));
#else
  return Unavailable(solve, side, triangle, trans, diagonal, alpha, a, b);
#endif
}

#undef IMCE_BLAS_CUBLAS

#define IMCE_BLAS_CUBLAS_INSTANCES(T)                                          \
  template Status CublasGemv<T>(Transpose, Matrix<const T>, Vector<const T>,   \
                                T, T, Vector<T>) noexcept;                     \
  template Status CublasGbmv<T>(Transpose, index_t, index_t, index_t,          \
                                Matrix<const T>, Vector<const T>, T, T,        \
                                Vector<T>) noexcept;                           \
  template Status CublasSymv<T>(Triangle, Matrix<const T>, Vector<const T>, T, \
                                T, Vector<T>) noexcept;                        \
  template Status CublasSbmv<T>(Triangle, index_t, Matrix<const T>,            \
                                Vector<const T>, T, T, Vector<T>) noexcept;    \
  template Status CublasSpmv<T>(Triangle, const T*, Vector<const T>, T, T,     \
                                Vector<T>) noexcept;                           \
  template Status CublasTrmv<T>(bool, Triangle, Transpose, Diagonal,           \
                                Matrix<const T>, Vector<T>) noexcept;          \
  template Status CublasTbmv<T>(bool, Triangle, Transpose, Diagonal, index_t,  \
                                Matrix<const T>, Vector<T>) noexcept;          \
  template Status CublasTpmv<T>(bool, Triangle, Transpose, Diagonal, const T*, \
                                Vector<T>) noexcept;                           \
  template Status CublasGer<T>(bool, T, Vector<const T>, Vector<const T>,      \
                               Matrix<T>) noexcept;                            \
  template Status CublasSyr<T>(Triangle, BlasReal<T>, Vector<const T>,         \
                               Matrix<T>) noexcept;                            \
  template Status CublasSpr<T>(Triangle, BlasReal<T>, Vector<const T>,         \
                               std::add_pointer_t<T>) noexcept;                \
  template Status CublasSyr2<T>(Triangle, T, Vector<const T>, Vector<const T>, \
                                Matrix<T>) noexcept;                           \
  template Status CublasSpr2<T>(Triangle, T, Vector<const T>, Vector<const T>, \
                                std::add_pointer_t<T>) noexcept;               \
  template Status CublasGemm<T>(Transpose, Transpose, index_t, T,              \
                                Matrix<const T>, Matrix<const T>, T,           \
                                Matrix<T>) noexcept;                           \
  template Status CublasSymm<T>(bool, Side, Triangle, T, Matrix<const T>,      \
                                Matrix<const T>, T, Matrix<T>) noexcept;       \
  template Status CublasSyrk<T>(Triangle, Transpose, index_t, T,               \
                                Matrix<const T>, T, Matrix<T>) noexcept;       \
  template Status CublasHerk<T>(Triangle, Transpose, index_t, BlasReal<T>,     \
                                Matrix<const T>, BlasReal<T>,                  \
                                Matrix<T>) noexcept;                           \
  template Status CublasSyr2k<T>(Triangle, Transpose, index_t, T,              \
                                 Matrix<const T>, Matrix<const T>, T,          \
                                 Matrix<T>) noexcept;                          \
  template Status CublasHer2k<T>(Triangle, Transpose, index_t, T,              \
                                 Matrix<const T>, Matrix<const T>,             \
                                 BlasReal<T>, Matrix<T>) noexcept;             \
  template Status CublasTrmm<T>(bool, Side, Triangle, Transpose, Diagonal, T,  \
                                Matrix<const T>, Matrix<T>) noexcept;

IMCE_BLAS_CUBLAS_INSTANCES(float)
IMCE_BLAS_CUBLAS_INSTANCES(double)
IMCE_BLAS_CUBLAS_INSTANCES(Complex<float>)
IMCE_BLAS_CUBLAS_INSTANCES(Complex<double>)

#undef IMCE_BLAS_CUBLAS_INSTANCES

}  // namespace imce::internal_blas
