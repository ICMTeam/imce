// SPDX-License-Identifier: Apache-2.0
// The IMCE implementation of the dense factorisations of
// foundation/linalg/factor (CTX-F-FACTOR, dense_factor.h): unblocked host
// algorithms on matrices stored by columns, written from the algorithms of
// Golub and Van Loan (Matrix Computations, 4th ed.: 3.4 LU with partial
// pivoting, 4.2 Cholesky, 4.4 Bunch–Kaufman as in Reference LAPACK xSYTF2,
// 5.1–5.4 Householder QR and QR with column pivoting, 7.4–7.5 the
// Hessenberg form and the Francis double-shift step, 8.5 Jacobi methods)
// and from the storage conventions of Reference LAPACK 3.12. The checks,
// the provider dispatch and the singular-threshold reports are in
// dense_factor.cc; every function here assumes valid, host-resident,
// non-overlapping operands.
#ifndef IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_KERNELS_H_
#define IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_KERNELS_H_

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"

namespace imce::internal_factor {

using internal_blas::Matrix;

// The unit roundoff u = epsilon / 2 of T.
template <class T>
constexpr T kUnitRoundoff = std::numeric_limits<T>::epsilon() / 2;

// The machine epsilon of T (the spacing of T at 1), the scale of the
// negligibility tests of the Jacobi and Hessenberg QR iterations below.
template <class T>
constexpr T MachineEpsilon() noexcept {
  return std::numeric_limits<T>::epsilon();
}

// ------------------------------------------------------------ utilities

// The largest magnitude of the elements of `a` (of its lower triangle when
// `lower`), and whether every element read is finite.
template <class T>
struct Scan {
  T largest = 0;
  bool finite = true;
};

template <class T>
Scan<T> ScanMatrix(Matrix<const T> a, bool lower) noexcept {
  Scan<T> scan;
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = lower ? j : 0; i < a.rows; ++i) {
      const T v = a(i, j);
      if (!std::isfinite(v)) {
        scan.finite = false;
      } else {
        scan.largest = std::max(scan.largest, std::abs(v));
      }
    }
  }
  return scan;
}

// The exponent e with largest * 2^-e in [1/2, 1) (0 for 0): dividing by
// 2^e is exact for the normal elements.
template <class T>
int ScaleExponent(T largest) noexcept {
  if (largest == 0) {
    return 0;
  }
  int e = 0;
  static_cast<void>(std::frexp(largest, &e));
  return e;
}

// Multiplies every element of `a` (its lower triangle when `lower`) by
// 2^e.
template <class T>
void ScaleMatrix(Matrix<T> a, int e, bool lower) noexcept {
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = lower ? j : 0; i < a.rows; ++i) {
      a(i, j) = std::ldexp(a(i, j), e);
    }
  }
}

// The Euclidean norm of x[0], x[inc], ..., x[(n-1) inc], scaled by its
// largest magnitude so that no square overflows or underflows harmfully.
template <class T>
T Norm2(const T* x, index_t n, index_t inc) noexcept {
  T largest = 0;
  for (index_t i = 0; i < n; ++i) {
    largest = std::max(largest, std::abs(x[i * inc]));
  }
  if (largest == 0) {
    return 0;
  }
  T sum = 0;
  for (index_t i = 0; i < n; ++i) {
    const T r = x[i * inc] / largest;
    sum += r * r;
  }
  return largest * std::sqrt(sum);
}

// Swaps rows r and s of the columns [0, cols) of `a`.
template <class T>
void SwapRows(Matrix<T> a, index_t r, index_t s) noexcept {
  for (index_t j = 0; j < a.cols; ++j) {
    std::swap(a(r, j), a(s, j));
  }
}

// Swaps columns p and q of `a`.
template <class T>
void SwapColumns(Matrix<T> a, index_t p, index_t q) noexcept {
  for (index_t i = 0; i < a.rows; ++i) {
    std::swap(a(i, p), a(i, q));
  }
}

// ------------------------------------------------------------------- LU

// xGETF2: P A = L U with partial pivoting, the first of equal magnitudes.
// A zero column below the diagonal leaves the step without elimination.
template <class T>
void Lu(Matrix<T> a, index_t* pivots) noexcept {
  const index_t n = a.rows;
  for (index_t k = 0; k < n; ++k) {
    index_t p = k;
    for (index_t i = k + 1; i < n; ++i) {
      if (std::abs(a(i, k)) > std::abs(a(p, k))) {
        p = i;
      }
    }
    pivots[k] = p;
    if (a(p, k) == 0) {
      continue;
    }
    if (p != k) {
      SwapRows(a, k, p);
    }
    const T pivot = a(k, k);
    for (index_t i = k + 1; i < n; ++i) {
      a(i, k) /= pivot;
    }
    for (index_t j = k + 1; j < n; ++j) {
      const T akj = a(k, j);
      for (index_t i = k + 1; i < n; ++i) {
        a(i, j) -= a(i, k) * akj;
      }
    }
  }
}

// xGETRS ('N'): B <- A^-1 B from the factor of Lu().
template <class T>
void LuSolveKernel(Matrix<const T> lu, const index_t* pivots,
                   Matrix<T> b) noexcept {
  const index_t n = lu.rows;
  for (index_t k = 0; k < n; ++k) {
    if (pivots[k] != k) {
      SwapRows(b, k, pivots[k]);
    }
  }
  for (index_t c = 0; c < b.cols; ++c) {
    for (index_t k = 0; k < n; ++k) {  // L y = P b, unit diagonal
      const T bk = b(k, c);
      for (index_t i = k + 1; i < n; ++i) {
        b(i, c) -= lu(i, k) * bk;
      }
    }
    for (index_t k = n - 1; k >= 0; --k) {  // U x = y
      b(k, c) /= lu(k, k);
      const T bk = b(k, c);
      for (index_t i = 0; i < k; ++i) {
        b(i, c) -= lu(i, k) * bk;
      }
    }
  }
}

// The 1-norm of the inverse computed from the factor of Lu(): the largest
// column sum of |X|, X solving (P^T L U) X = I column by column through
// LuSolveKernel() in `column` (n values); infinity when a column is not
// finite.
template <class T>
T LuInverseNorm1(Matrix<const T> lu, const index_t* pivots,
                 T* column) noexcept {
  const index_t n = lu.rows;
  T norm = 0;
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      column[i] = i == j ? T{1} : T{0};
    }
    LuSolveKernel(lu, pivots, Matrix<T>{column, n, 1, std::max<index_t>(n, 1)});
    T sum = 0;
    for (index_t i = 0; i < n; ++i) {
      sum += std::abs(column[i]);
    }
    if (!std::isfinite(sum)) {
      return std::numeric_limits<T>::infinity();
    }
    norm = std::max(norm, sum);
  }
  return norm;
}

// ------------------------------------------------------------- Cholesky

// xPOTF2 ('L'): A = L L^T column by column. Returns the first column whose
// pivot d_k is not above `threshold` (or is NaN), or -1 when every pivot
// passes; the columns before it hold L.
template <class T>
index_t Cholesky(Matrix<T> a, T threshold) noexcept {
  const index_t n = a.rows;
  for (index_t j = 0; j < n; ++j) {
    T d = a(j, j);
    for (index_t k = 0; k < j; ++k) {
      d -= a(j, k) * a(j, k);
    }
    if (!(d > threshold)) {
      return j;
    }
    const T ljj = std::sqrt(d);
    a(j, j) = ljj;
    for (index_t i = j + 1; i < n; ++i) {
      T v = a(i, j);
      for (index_t k = 0; k < j; ++k) {
        v -= a(i, k) * a(j, k);
      }
      a(i, j) = v / ljj;
    }
  }
  return -1;
}

// xPOTRS ('L'): B <- (L L^T)^-1 B.
template <class T>
void CholeskySolveKernel(Matrix<const T> l, Matrix<T> b) noexcept {
  const index_t n = l.rows;
  for (index_t c = 0; c < b.cols; ++c) {
    for (index_t k = 0; k < n; ++k) {  // L y = b
      b(k, c) /= l(k, k);
      const T bk = b(k, c);
      for (index_t i = k + 1; i < n; ++i) {
        b(i, c) -= l(i, k) * bk;
      }
    }
    for (index_t k = n - 1; k >= 0; --k) {  // L^T x = y
      T v = b(k, c);
      for (index_t i = k + 1; i < n; ++i) {
        v -= l(i, k) * b(i, c);
      }
      b(k, c) = v / l(k, k);
    }
  }
}

// ----------------------------------------------------------------- LDLT

// The Bunch–Kaufman choice at step k of Ldlt(): the row kp to bring to
// position k + step - 1 and the block size, as in xSYTF2 ('L'); step 0
// means a zero column (no elimination).
struct BunchKaufmanChoice {
  index_t kp = 0;
  index_t step = 1;
};

template <class T>
BunchKaufmanChoice ChoosePivot(Matrix<const T> a, index_t k) noexcept {
  const index_t n = a.rows;
  const T alpha = (1 + std::sqrt(T{17})) / 8;
  const T absakk = std::abs(a(k, k));
  index_t imax = k;
  T colmax = 0;
  for (index_t i = k + 1; i < n; ++i) {
    if (std::abs(a(i, k)) > colmax) {
      colmax = std::abs(a(i, k));
      imax = i;
    }
  }
  if (std::max(absakk, colmax) == 0) {
    return {k, 0};
  }
  if (absakk >= alpha * colmax) {
    return {k, 1};
  }
  T rowmax = 0;  // the largest off-diagonal magnitude in row/column imax
  for (index_t j = k; j < imax; ++j) {
    rowmax = std::max(rowmax, std::abs(a(imax, j)));
  }
  for (index_t i = imax + 1; i < n; ++i) {
    rowmax = std::max(rowmax, std::abs(a(i, imax)));
  }
  if (absakk >= alpha * colmax * (colmax / rowmax)) {
    return {k, 1};
  }
  if (std::abs(a(imax, imax)) >= alpha * rowmax) {
    return {imax, 1};
  }
  return {imax, 2};
}

// Interchanges rows and columns kk and kp (kp > kk) of the trailing
// symmetric matrix stored in the lower triangle, as xSYTF2 ('L').
template <class T>
void SymmetricSwap(Matrix<T> a, index_t k, index_t kk, index_t kp,
                   index_t step) noexcept {
  const index_t n = a.rows;
  for (index_t i = kp + 1; i < n; ++i) {
    std::swap(a(i, kk), a(i, kp));
  }
  for (index_t j = kk + 1; j < kp; ++j) {
    std::swap(a(j, kk), a(kp, j));
  }
  std::swap(a(kk, kk), a(kp, kp));
  if (step == 2) {
    std::swap(a(k + 1, k), a(kp, k));
  }
}

// The rank-1 update of a 1 x 1 pivot at k.
template <class T>
void EliminateOne(Matrix<T> a, index_t k) noexcept {
  const index_t n = a.rows;
  const T d11 = 1 / a(k, k);
  for (index_t j = k + 1; j < n; ++j) {
    const T f = d11 * a(j, k);
    for (index_t i = j; i < n; ++i) {
      a(i, j) -= a(i, k) * f;
    }
  }
  for (index_t i = k + 1; i < n; ++i) {
    a(i, k) *= d11;
  }
}

// The rank-2 update of a 2 x 2 pivot at k, k + 1, as xSYTF2 ('L').
template <class T>
void EliminateTwo(Matrix<T> a, index_t k) noexcept {
  const index_t n = a.rows;
  T d21 = a(k + 1, k);
  const T d11 = a(k + 1, k + 1) / d21;
  const T d22 = a(k, k) / d21;
  const T t = 1 / ((d11 * d22) - 1);
  d21 = t / d21;
  for (index_t j = k + 2; j < n; ++j) {
    const T wk = d21 * ((d11 * a(j, k)) - a(j, k + 1));
    const T wkp1 = d21 * ((d22 * a(j, k + 1)) - a(j, k));
    for (index_t i = j; i < n; ++i) {
      a(i, j) -= (a(i, k) * wk) + (a(i, k + 1) * wkp1);
    }
    a(j, k) = wk;
    a(j, k + 1) = wkp1;
  }
}

// xSYTF2 ('L'): P A P^T = L D L^T with Bunch–Kaufman pivoting.
template <class T>
void Ldlt(Matrix<T> a, index_t* pivots) noexcept {
  const index_t n = a.rows;
  index_t k = 0;
  while (k < n) {
    const BunchKaufmanChoice choice =
        ChoosePivot(Matrix<const T>{a.data, a.rows, a.cols, a.ld}, k);
    if (choice.step == 0) {
      pivots[k] = k;
      ++k;
      continue;
    }
    const index_t kk = k + choice.step - 1;
    if (choice.kp != kk) {
      SymmetricSwap(a, k, kk, choice.kp, choice.step);
    }
    if (choice.step == 1) {
      EliminateOne(a, k);
      pivots[k] = choice.kp;
    } else {
      EliminateTwo(a, k);
      pivots[k] = -(choice.kp + 1);
      pivots[k + 1] = -(choice.kp + 1);
    }
    k += choice.step;
  }
}

// The eigenvalue of least magnitude of the symmetric block [[p, q], [q, r]],
// as |det| / (largest eigenvalue magnitude).
template <class T>
T SmallestEigenvalueMagnitude(T p, T q, T r) noexcept {
  const T mean = (p + r) / 2;
  const T radius = std::hypot((p - r) / 2, q);
  const T largest = std::abs(mean) + radius;
  if (largest == 0) {
    return 0;
  }
  return std::abs((p * r) - (q * q)) / largest;
}

// The first block of D with an eigenvalue of magnitude at most
// `threshold`, or -1.
template <class T>
index_t LdltSingularBlock(Matrix<const T> a, const index_t* pivots,
                          T threshold) noexcept {
  index_t k = 0;
  while (k < a.rows) {
    if (pivots[k] >= 0) {
      if (!(std::abs(a(k, k)) > threshold)) {
        return k;
      }
      ++k;
    } else {
      if (!(SmallestEigenvalueMagnitude(a(k, k), a(k + 1, k), a(k + 1, k + 1)) >
            threshold)) {
        return k;
      }
      k += 2;
    }
  }
  return -1;
}

// The forward half of xSYTRS ('L'): B <- D^-1 L^-1 P B.
template <class T>
void LdltForward(Matrix<const T> a, const index_t* pivots,
                 Matrix<T> b) noexcept {
  const index_t n = a.rows;
  index_t k = 0;
  while (k < n) {
    if (pivots[k] >= 0) {
      if (pivots[k] != k) {
        SwapRows(b, k, pivots[k]);
      }
      for (index_t c = 0; c < b.cols; ++c) {
        const T bk = b(k, c);
        for (index_t i = k + 1; i < n; ++i) {
          b(i, c) -= a(i, k) * bk;
        }
        b(k, c) /= a(k, k);
      }
      ++k;
      continue;
    }
    const index_t kp = -pivots[k] - 1;
    if (kp != k + 1) {
      SwapRows(b, k + 1, kp);
    }
    const T akm1k = a(k + 1, k);
    const T akm1 = a(k, k) / akm1k;
    const T ak = a(k + 1, k + 1) / akm1k;
    const T denom = (akm1 * ak) - 1;
    for (index_t c = 0; c < b.cols; ++c) {
      const T b0 = b(k, c);
      const T b1 = b(k + 1, c);
      for (index_t i = k + 2; i < n; ++i) {
        b(i, c) -= (a(i, k) * b0) + (a(i, k + 1) * b1);
      }
      const T bkm1 = b0 / akm1k;
      const T bk = b1 / akm1k;
      b(k, c) = ((ak * bkm1) - bk) / denom;
      b(k + 1, c) = ((akm1 * bk) - bkm1) / denom;
    }
    k += 2;
  }
}

// The backward half of xSYTRS ('L'): B <- P^T L^-T B.
template <class T>
void LdltBackward(Matrix<const T> a, const index_t* pivots,
                  Matrix<T> b) noexcept {
  const index_t n = a.rows;
  index_t k = n - 1;
  while (k >= 0) {
    const bool two = pivots[k] < 0;
    const index_t first = two ? k - 1 : k;
    for (index_t c = 0; c < b.cols; ++c) {
      for (index_t col = first; col <= k; ++col) {
        T v = b(col, c);
        for (index_t i = k + 1; i < n; ++i) {
          v -= a(i, col) * b(i, c);
        }
        b(col, c) = v;
      }
    }
    const index_t kp = two ? -pivots[k] - 1 : pivots[k];
    if (kp != k) {
      SwapRows(b, k, kp);
    }
    k = first - 1;
  }
}

// ------------------------------------------------------------ Householder

// xLARFG: chooses beta, tau and v (v_0 = 1) with H (alpha; x) = (beta; 0),
// H = I - tau v v^T; overwrites x by v_1.. and returns tau, alpha by beta.
template <class T>
T Reflector(T& alpha, T* x, index_t n, index_t inc) noexcept {
  const T xnorm = Norm2(x, n, inc);
  if (xnorm == 0) {
    return 0;
  }
  const T beta = -std::copysign(std::hypot(alpha, xnorm), alpha);
  const T tau = (beta - alpha) / beta;
  const T divisor = alpha - beta;
  for (index_t i = 0; i < n; ++i) {
    x[i * inc] /= divisor;
  }
  alpha = beta;
  return tau;
}

// xLARF (left): C <- (I - tau v v^T) C for the rows [r0, r0 + len) of C,
// v = (1; v_1..) with v_1.. at v[inc], v[2 inc], ...
template <class T>
void ApplyReflectorLeft(T tau, const T* v, index_t inc, Matrix<T> c, index_t r0,
                        index_t len, index_t c0) noexcept {
  if (tau == 0) {
    return;
  }
  for (index_t j = c0; j < c.cols; ++j) {
    T w = c(r0, j);
    for (index_t i = 1; i < len; ++i) {
      w += v[i * inc] * c(r0 + i, j);
    }
    w *= tau;
    c(r0, j) -= w;
    for (index_t i = 1; i < len; ++i) {
      c(r0 + i, j) -= v[i * inc] * w;
    }
  }
}

// xLARF (right): C <- C (I - tau v v^T) for the columns [c0, c0 + len) of
// the rows [0, rows) of C.
template <class T>
void ApplyReflectorRight(T tau, const T* v, index_t inc, Matrix<T> c,
                         index_t c0, index_t len, index_t rows) noexcept {
  if (tau == 0) {
    return;
  }
  for (index_t i = 0; i < rows; ++i) {
    T w = c(i, c0);
    for (index_t j = 1; j < len; ++j) {
      w += c(i, c0 + j) * v[j * inc];
    }
    w *= tau;
    c(i, c0) -= w;
    for (index_t j = 1; j < len; ++j) {
      c(i, c0 + j) -= w * v[j * inc];
    }
  }
}

// xGEQR2: A = Q R.
template <class T>
void Qr(Matrix<T> a, T* tau, index_t tau_inc) noexcept {
  const index_t k = std::min(a.rows, a.cols);
  for (index_t i = 0; i < k; ++i) {
    const index_t len = a.rows - i;
    T* x = len > 1 ? &a(i + 1, i) : &a(i, i);
    const T t = Reflector(a(i, i), x, len - 1, 1);
    tau[i * tau_inc] = t;
    ApplyReflectorLeft(t, &a(i, i), 1, a, i, len, i + 1);
  }
}

// Updates the partial column norms after step i of QrPivoted(), as
// xLAQP2 (recomputed when cancellation has eaten half the digits).
template <class T>
void DowndateNorms(Matrix<T> a, index_t i, T* vn1, T* vn2) noexcept {
  const T tol3z = std::sqrt(std::numeric_limits<T>::epsilon());
  for (index_t j = i + 1; j < a.cols; ++j) {
    if (vn1[j] == 0) {
      continue;
    }
    const T ratio = std::abs(a(i, j)) / vn1[j];
    const T temp = std::max(T{0}, (1 - ratio) * (1 + ratio));
    const T scale = vn1[j] / vn2[j];
    if (temp * scale * scale <= tol3z) {
      const index_t rest = a.rows - i - 1;
      vn1[j] = rest > 0 ? Norm2(&a(i + 1, j), rest, 1) : T{0};
      vn2[j] = vn1[j];
    } else {
      vn1[j] *= std::sqrt(temp);
    }
  }
}

// xGEQP3 (unblocked, xLAQP2): A P = Q R; `norms` holds 2 n scratch values.
template <class T>
void QrPivoted(Matrix<T> a, index_t* permutation, index_t perm_inc, T* tau,
               index_t tau_inc, T* norms) noexcept {
  const index_t n = a.cols;
  T* vn1 = norms;
  T* vn2 = norms + n;
  for (index_t j = 0; j < n; ++j) {
    permutation[j * perm_inc] = j;
    // No element is addressed in a matrix without rows (its data may be
    // null).
    vn1[j] = a.rows > 0 ? Norm2(&a(0, j), a.rows, 1) : T{0};
    vn2[j] = vn1[j];
  }
  const index_t k = std::min(a.rows, n);
  for (index_t i = 0; i < k; ++i) {
    index_t pvt = i;
    for (index_t j = i + 1; j < n; ++j) {
      if (vn1[j] > vn1[pvt]) {
        pvt = j;
      }
    }
    if (pvt != i) {
      SwapColumns(a, pvt, i);
      std::swap(permutation[pvt * perm_inc], permutation[i * perm_inc]);
      vn1[pvt] = vn1[i];
      vn2[pvt] = vn2[i];
    }
    const index_t len = a.rows - i;
    T* x = len > 1 ? &a(i + 1, i) : &a(i, i);
    const T t = Reflector(a(i, i), x, len - 1, 1);
    tau[i * tau_inc] = t;
    ApplyReflectorLeft(t, &a(i, i), 1, a, i, len, i + 1);
    DowndateNorms(a, i, vn1, vn2);
  }
}

// xORM2R (left): C <- Q C or Q^T C with Q = H_0 H_1 ... H_{k-1}.
template <class T>
void ApplyQ(bool transpose, Matrix<const T> qr, const T* tau, index_t tau_inc,
            Matrix<T> c) noexcept {
  const index_t k = std::min(qr.rows, qr.cols);
  for (index_t step = 0; step < k; ++step) {
    const index_t i = transpose ? step : k - 1 - step;
    ApplyReflectorLeft(tau[i * tau_inc], &qr(i, i), 1, c, i, qr.rows - i, 0);
  }
}

// ---------------------------------------------------------------- Jacobi

// The number of sweeps after which the Jacobi iterations report.
inline constexpr int kMaxSweeps = 100;

// The rotation (c, s) of one Jacobi step for the 2 x 2 symmetric matrix
// [[p, q], [q, r]], q != 0, that zeroes q (Golub and Van Loan, 8.5.2).
template <class T>
std::pair<T, T> JacobiRotation(T p, T q, T r) noexcept {
  const T theta = (r - p) / (2 * q);
  const T t =
      std::copysign(T{1}, theta) / (std::abs(theta) + std::hypot(T{1}, theta));
  const T c = 1 / std::sqrt(1 + (t * t));
  return {c, c * t};
}

// Rotates columns p and q of `a`: (a_p, a_q) <- (c a_p - s a_q,
// s a_p + c a_q).
template <class T>
void RotateColumns(Matrix<T> a, index_t p, index_t q, T c, T s) noexcept {
  for (index_t i = 0; i < a.rows; ++i) {
    const T ap = a(i, p);
    const T aq = a(i, q);
    a(i, p) = (c * ap) - (s * aq);
    a(i, q) = (s * ap) + (c * aq);
  }
}

// The largest magnitude in column p of w.
template <class T>
T ColumnLargest(Matrix<T> w, index_t p) noexcept {
  T largest = 0;
  for (index_t i = 0; i < w.rows; ++i) {
    largest = std::max(largest, std::abs(w(i, p)));
  }
  return largest;
}

// t = sign(theta) / (|theta| + sqrt(1 + theta^2)) for theta = scale * x,
// scale > 0, without forming theta when it would overflow: for |theta| at
// least 1 / sqrt(epsilon), t = 1 / (2 theta) to relative precision
// epsilon.
template <class T>
T JacobiTangent(T scale, T x) noexcept {
  const T big = 1 / std::sqrt(std::numeric_limits<T>::epsilon());
  if (std::abs(x) < big / scale) {
    const T theta = scale * x;
    return std::copysign(T{1}, theta) /
           (std::abs(theta) + std::hypot(T{1}, theta));
  }
  return (1 / scale) / (2 * x);
}

// The rotation (c, s) that makes columns p and q of w orthogonal, from
// their largest magnitudes sp, sq > 0 and the inner products alpha, beta
// and gamma of the columns divided by them (alpha, beta >= 1): the Gram
// matrix of the columns is [[sp^2 alpha, sp sq gamma], [., sq^2 beta]], so
// theta = (r beta - alpha / r) / (2 gamma) with r = sq / sp, formed as
// r ((beta - alpha / r / r) / (2 gamma)) for r >= 1 and as
// (1 / r) ((r beta r - alpha) / (2 gamma)) otherwise, which neither
// overflows nor loses the relative size of the columns.
template <class T>
std::pair<T, T> ScaledRotation(T sp, T sq, T alpha, T beta, T gamma) noexcept {
  const T r = sq / sp;
  const T t =
      r >= 1 ? JacobiTangent(r, (beta - ((alpha / r) / r)) / (2 * gamma))
             : JacobiTangent(1 / r, (((r * beta) * r) - alpha) / (2 * gamma));
  const T c = 1 / std::sqrt(1 + (t * t));
  return {c, c * t};
}

// One-sided Jacobi (Hestenes) on the columns of w (rows >= cols): makes
// them orthogonal to relative precision epsilon, applying the same
// rotations to the columns of v when v.data is not null. The inner
// products of a pair are formed from the columns divided by their largest
// magnitudes, so that columns of very different sizes neither underflow
// nor overflow in them; the test |cos| <= epsilon is scale-free. w must be
// scaled so that its largest magnitude is in [1/2, 1) (or be zero): a
// column that falls entirely below the smallest normal number is set to
// zero. Returns false when kMaxSweeps sweeps do not converge.
template <class T>
bool OneSidedJacobi(Matrix<T> w, Matrix<T> v) noexcept {
  // The rounding error of a computed gamma is about sqrt(m) eps
  // sqrt(alpha beta), so a smaller threshold can rotate on noise forever
  // (LAPACK dgesvj uses the same tolerance).
  const T eps = std::sqrt(static_cast<T>(std::max<index_t>(w.rows, 1))) *
                std::numeric_limits<T>::epsilon();
  for (int sweep = 0; sweep < kMaxSweeps; ++sweep) {
    bool rotated = false;
    for (index_t p = 0; p + 1 < w.cols; ++p) {
      for (index_t q = p + 1; q < w.cols; ++q) {
        const T sp = ColumnLargest(w, p);
        const T sq = ColumnLargest(w, q);
        // A column whose largest magnitude is below the smallest normal
        // number holds only subnormal elements, whose absolute rounding
        // error (half the smallest subnormal) is no longer below epsilon
        // times the column: its cosine with another column is then noise
        // of order one, and rotations on it can cycle between two
        // roundings without converging (with and without fused
        // multiply-add). The caller scales w so that its largest
        // magnitude is in [1/2, 1), so setting such a column to zero
        // changes the matrix by at most sqrt(rows) times the smallest
        // normal number per column, far below epsilon times its norm (as
        // for the rotation that underflows below); its singular value is
        // then zero and its vector is completed.
        const T tiny = std::numeric_limits<T>::min();
        if (sp < tiny || sq < tiny) {
          for (index_t i = 0; i < w.rows; ++i) {
            if (sp < tiny) {
              w(i, p) = 0;
            }
            if (sq < tiny) {
              w(i, q) = 0;
            }
          }
          continue;
        }
        T alpha = 0;
        T beta = 0;
        T gamma = 0;
        for (index_t i = 0; i < w.rows; ++i) {
          const T x = w(i, p) / sp;
          const T y = w(i, q) / sq;
          alpha += x * x;
          beta += y * y;
          gamma += x * y;
        }
        if (gamma == 0 ||
            std::abs(gamma) <= eps * std::sqrt(alpha) * std::sqrt(beta)) {
          continue;
        }
        const auto [c, s] = ScaledRotation(sp, sq, alpha, beta, gamma);
        if (s == 0) {
          // The rotation underflows to the identity, which needs the
          // smaller column below about 1e-38 (float) or 1e-308 (double)
          // times the larger, far outside the numeric domain: it is a
          // rounding residue, and setting it to zero changes the matrix by
          // much less than epsilon times its norm (LAPACK dgesvj also
          // drops negligible columns). Its singular value is then zero.
          const index_t small =
              sp * std::sqrt(alpha) <= sq * std::sqrt(beta) ? p : q;
          for (index_t i = 0; i < w.rows; ++i) {
            w(i, small) = 0;
          }
          continue;
        }
        rotated = true;
        RotateColumns(w, p, q, c, s);
        if (v.data != nullptr) {
          RotateColumns(v, p, q, c, s);
        }
      }
    }
    if (!rotated) {
      return true;
    }
  }
  return false;
}

// Two-sided cyclic Jacobi on the full symmetric matrix s, applying the
// rotations to the columns of v when v.data is not null. Returns false
// when kMaxSweeps sweeps do not converge.
template <class T>
bool SymmetricJacobi(Matrix<T> s, Matrix<T> v) noexcept {
  const T eps = MachineEpsilon<T>();
  const index_t n = s.rows;
  for (int sweep = 0; sweep < kMaxSweeps; ++sweep) {
    bool rotated = false;
    for (index_t p = 0; p + 1 < n; ++p) {
      for (index_t q = p + 1; q < n; ++q) {
        const T apq = s(p, q);
        const T app = s(p, p);
        const T aqq = s(q, q);
        if (apq == 0 || std::abs(apq) <= eps * std::sqrt(std::abs(app)) *
                                             std::sqrt(std::abs(aqq))) {
          continue;
        }
        rotated = true;
        const auto [c, sn] = JacobiRotation(app, apq, aqq);
        const T t = sn / c;
        RotateColumns(s, p, q, c, sn);
        for (index_t k = 0; k < n; ++k) {  // rows: J^T S
          const T sp = s(p, k);
          const T sq = s(q, k);
          s(p, k) = (c * sp) - (sn * sq);
          s(q, k) = (sn * sp) + (c * sq);
        }
        s(p, p) = app - (t * apq);
        s(q, q) = aqq + (t * apq);
        s(p, q) = 0;
        s(q, p) = 0;
        if (v.data != nullptr) {
          RotateColumns(v, p, q, c, sn);
        }
      }
    }
    if (!rotated) {
      return true;
    }
  }
  return false;
}

// ------------------------------------------------------ general eigenvalues

// xGEHD2: reduces a to upper Hessenberg form H = Q^T A Q in place and
// zeroes the elements below the first subdiagonal.
template <class T>
void Hessenberg(Matrix<T> a) noexcept {
  const index_t n = a.rows;
  for (index_t k = 0; k + 2 < n; ++k) {
    const index_t len = n - k - 1;
    const T t = Reflector(a(k + 1, k), &a(k + 2, k), len - 1, 1);
    const T beta = a(k + 1, k);
    a(k + 1, k) = 1;
    ApplyReflectorRight(t, &a(k + 1, k), 1, a, k + 1, len, n);
    ApplyReflectorLeft(t, &a(k + 1, k), 1, a, k + 1, len, k + 1);
    a(k + 1, k) = beta;
    for (index_t i = k + 2; i < n; ++i) {
      a(i, k) = 0;
    }
  }
}

// The state of the Francis iteration on the active block [l, nn].
template <class T>
struct Francis {
  Matrix<T> h;
  T* wr = nullptr;
  T* wi = nullptr;
  index_t inc_r = 1;
  index_t inc_i = 1;
  T shift = 0;  // the accumulated exceptional shift
};

// The largest l <= nn with a negligible h(l, l-1) (set to zero), or 0.
template <class T>
index_t SmallSubdiagonal(Matrix<T> h, index_t nn, T norm) noexcept {
  const T eps = MachineEpsilon<T>();
  for (index_t l = nn; l >= 1; --l) {
    T s = std::abs(h(l - 1, l - 1)) + std::abs(h(l, l));
    if (s == 0) {
      s = norm;
    }
    if (std::abs(h(l, l - 1)) <= eps * s) {
      h(l, l - 1) = 0;
      return l;
    }
  }
  return 0;
}

// Stores the eigenvalues of the trailing 2 x 2 block at nn - 1, nn.
template <class T>
void TwoByTwo(Francis<T>& f, index_t nn) noexcept {
  Matrix<T> h = f.h;
  T x = h(nn, nn);
  const T y = h(nn - 1, nn - 1);
  const T w = h(nn, nn - 1) * h(nn - 1, nn);
  const T p = (y - x) / 2;
  const T q = (p * p) + w;
  T z = std::sqrt(std::abs(q));
  x += f.shift;
  if (q >= 0) {
    z = p + std::copysign(z, p);
    f.wr[(nn - 1) * f.inc_r] = x + z;
    f.wr[nn * f.inc_r] = z != 0 ? x - (w / z) : x + z;
    f.wi[(nn - 1) * f.inc_i] = 0;
    f.wi[nn * f.inc_i] = 0;
  } else {
    f.wr[(nn - 1) * f.inc_r] = x + p;
    f.wr[nn * f.inc_r] = x + p;
    f.wi[(nn - 1) * f.inc_i] = z;
    f.wi[nn * f.inc_i] = -z;
  }
}

// The shift vector (p, q, r) of the double step starting at row m.
template <class T>
struct ShiftVector {
  T p = 0;
  T q = 0;
  T r = 0;
};

// Finds the row m in [l, nn-2] where the double step starts (two
// consecutive small subdiagonals) and its first column (p, q, r), for the
// shifts given by x, y and w.
template <class T>
std::pair<index_t, ShiftVector<T>> StartRow(Matrix<T> h, index_t l, index_t nn,
                                            T x, T y, T w) noexcept {
  const T eps = MachineEpsilon<T>();
  index_t m = nn - 2;
  ShiftVector<T> v;
  for (;; --m) {
    const T z = h(m, m);
    const T r = x - z;
    const T s = y - z;
    v.p = (((r * s) - w) / h(m + 1, m)) + h(m, m + 1);
    v.q = h(m + 1, m + 1) - z - r - s;
    v.r = h(m + 2, m + 1);
    const T scale = std::abs(v.p) + std::abs(v.q) + std::abs(v.r);
    v.p /= scale;
    v.q /= scale;
    v.r /= scale;
    if (m == l) {
      break;
    }
    const T u = std::abs(h(m, m - 1)) * (std::abs(v.q) + std::abs(v.r));
    const T bound = std::abs(v.p) * (std::abs(h(m - 1, m - 1)) + std::abs(z) +
                                     std::abs(h(m + 1, m + 1)));
    if (u <= eps * bound) {
      break;
    }
  }
  return {m, v};
}

// One Householder step k of the double-shift sweep on rows/columns
// [l, nn] (Golub and Van Loan, algorithm 7.5.1).
template <class T>
void SweepStep(Matrix<T> h, index_t l, index_t m, index_t nn, index_t k,
               ShiftVector<T>& v) noexcept {
  T scale = 1;
  if (k != m) {
    v.p = h(k, k - 1);
    v.q = h(k + 1, k - 1);
    v.r = k != nn - 1 ? h(k + 2, k - 1) : T{0};
    scale = std::abs(v.p) + std::abs(v.q) + std::abs(v.r);
    if (scale == 0) {
      return;
    }
    v.p /= scale;
    v.q /= scale;
    v.r /= scale;
  }
  const T s =
      std::copysign(std::sqrt((v.p * v.p) + (v.q * v.q) + (v.r * v.r)), v.p);
  if (s == 0) {
    return;
  }
  if (k == m) {
    if (l != m) {
      h(k, k - 1) = -h(k, k - 1);
    }
  } else {
    h(k, k - 1) = -s * scale;
  }
  const T p = v.p + s;
  const T x = p / s;
  const T y = v.q / s;
  const T z = v.r / s;
  const T q = v.q / p;
  const T r = v.r / p;
  const bool three = k != nn - 1;
  for (index_t j = k; j <= nn; ++j) {  // rows k, k+1, k+2
    T t = h(k, j) + (q * h(k + 1, j));
    if (three) {
      t += r * h(k + 2, j);
      h(k + 2, j) -= t * z;
    }
    h(k + 1, j) -= t * y;
    h(k, j) -= t * x;
  }
  const index_t last = std::min(nn, k + 3);
  for (index_t i = l; i <= last; ++i) {  // columns k, k+1, k+2
    T t = (x * h(i, k)) + (y * h(i, k + 1));
    if (three) {
      t += z * h(i, k + 2);
      h(i, k + 2) -= t * r;
    }
    h(i, k + 1) -= t * q;
    h(i, k) -= t;
  }
}

// One Francis double-shift iteration on the active block [l, nn]
// (nn - l >= 2); `its` counts the iterations on this block.
template <class T>
void FrancisIteration(Francis<T>& f, index_t l, index_t nn,
                      index_t its) noexcept {
  Matrix<T> h = f.h;
  T x = h(nn, nn);
  T y = h(nn - 1, nn - 1);
  T w = h(nn, nn - 1) * h(nn - 1, nn);
  if (its > 0 && its % 10 == 0) {  // exceptional shift
    f.shift += x;
    for (index_t i = 0; i <= nn; ++i) {
      h(i, i) -= x;
    }
    const T s = std::abs(h(nn, nn - 1)) + std::abs(h(nn - 1, nn - 2));
    x = T{0.75} * s;
    y = x;
    w = T{-0.4375} * s * s;
  }
  auto [m, v] = StartRow(h, l, nn, x, y, w);
  for (index_t i = m + 2; i <= nn; ++i) {
    h(i, i - 2) = 0;
    if (i != m + 2) {
      h(i, i - 3) = 0;
    }
  }
  for (index_t k = m; k <= nn - 1; ++k) {
    SweepStep(h, l, m, nn, k, v);
  }
}

// The eigenvalues of the upper Hessenberg matrix f.h (destroyed). Returns
// false when an eigenvalue takes more than 30 n iterations.
template <class T>
bool HessenbergEigenvalues(Francis<T>& f) noexcept {
  Matrix<T> h = f.h;
  const index_t n = h.rows;
  T norm = 0;
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i <= std::min(j + 1, n - 1); ++i) {
      norm += std::abs(h(i, j));
    }
  }
  index_t nn = n - 1;
  index_t its = 0;
  while (nn >= 0) {
    const index_t l = SmallSubdiagonal(h, nn, norm);
    if (l == nn) {
      f.wr[nn * f.inc_r] = h(nn, nn) + f.shift;
      f.wi[nn * f.inc_i] = 0;
      --nn;
      its = 0;
    } else if (l == nn - 1) {
      TwoByTwo(f, nn);
      nn -= 2;
      its = 0;
    } else {
      if (its >= 30 * n) {
        return false;
      }
      FrancisIteration(f, l, nn, its);
      ++its;
    }
  }
  return true;
}

}  // namespace imce::internal_factor

#endif  // IMCE_FOUNDATION_LINALG_FACTOR_SRC_FACTOR_KERNELS_H_
