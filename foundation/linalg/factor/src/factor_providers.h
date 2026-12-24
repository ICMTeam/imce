// SPDX-License-Identifier: Apache-2.0
// The provider entries of foundation/linalg/factor (CTX-F-FACTOR, ADR
// 0016): LAPACK on host matrices (factor_lapack.cc) and cuSOLVER on device
// matrices (factor_cusolver.cc). Each entry takes the matrices in their
// space and every vector (pivots, permutations, scalars of the reflectors,
// singular values, eigenvalues) as a contiguous host array of the stated
// length, indices from 0. dense_factor.cc calls them only after its checks
// and only when the provider is built in and selected; without the provider
// each entry returns ErrorCode::kUnavailable.
#ifndef IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_PROVIDERS_H_
#define IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_PROVIDERS_H_

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"

namespace imce::internal_factor {

using internal_blas::Matrix;

// Whether each provider is built in.
bool LapackBuilt() noexcept;
bool CusolverBuilt() noexcept;

// LAPACK (host). pivots and permutation: n entries.
template <class T>
Status LapackGetrf(Matrix<T> a, index_t* pivots) noexcept;
template <class T>
Status LapackGetrs(Matrix<const T> lu, const index_t* pivots,
                   Matrix<T> b) noexcept;
// Sets *failed to the first column whose pivot is not positive (or -1).
template <class T>
Status LapackPotrf(Matrix<T> a, index_t* failed) noexcept;
template <class T>
Status LapackPotrs(Matrix<const T> l, Matrix<T> b) noexcept;
template <class T>
Status LapackSytrf(Matrix<T> a, index_t* pivots) noexcept;
template <class T>
Status LapackSytrs(Matrix<const T> ldl, const index_t* pivots,
                   Matrix<T> b) noexcept;
template <class T>
Status LapackGeqrf(Matrix<T> a, T* tau) noexcept;
template <class T>
Status LapackGeqp3(Matrix<T> a, index_t* permutation, T* tau) noexcept;
template <class T>
Status LapackOrmqr(bool transpose, Matrix<const T> qr, const T* tau,
                   Matrix<T> c) noexcept;
// u.data and vt.data null for the values only. Sets *converged.
template <class T>
Status LapackGesvd(Matrix<T> a, T* s, Matrix<T> u, Matrix<T> vt,
                   bool* converged) noexcept;
template <class T>
Status LapackSyev(bool vectors, Matrix<T> a, T* w, bool* converged) noexcept;
template <class T>
Status LapackGeev(Matrix<T> a, T* wr, T* wi, bool* converged) noexcept;

// cuSOLVER (device matrices, host vectors).
template <class T>
Status CusolverGetrf(Matrix<T> a, index_t* pivots) noexcept;
template <class T>
Status CusolverGetrs(Matrix<const T> lu, const index_t* pivots,
                     Matrix<T> b) noexcept;
template <class T>
Status CusolverPotrf(Matrix<T> a, index_t* failed) noexcept;
template <class T>
Status CusolverPotrs(Matrix<const T> l, Matrix<T> b) noexcept;
template <class T>
Status CusolverGeqrf(Matrix<T> a, T* tau) noexcept;
template <class T>
Status CusolverOrmqr(bool transpose, Matrix<const T> qr, const T* tau,
                     Matrix<T> c) noexcept;
// rows >= cols; u.data and vt.data null for the values only.
template <class T>
Status CusolverGesvd(Matrix<T> a, T* s, Matrix<T> u, Matrix<T> vt,
                     bool* converged) noexcept;
template <class T>
Status CusolverSyevd(bool vectors, Matrix<T> a, T* w,
                     bool* converged) noexcept;

}  // namespace imce::internal_factor

#endif  // IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_PROVIDERS_H_
