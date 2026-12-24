// SPDX-License-Identifier: Apache-2.0
// The reference definitions of the BLAS level 2 and 3 routines for the
// tests of foundation/linalg/blas23 (CTX-F-BLAS23), written from the
// definitions of the Reference BLAS (Reference-LAPACK 3.12.1) on dense
// logical matrices: the tests build the full matrix a routine stands for
// (op(A) applied, a symmetric or Hermitian matrix completed from its
// triangle, a band or triangle with zeros outside it, a unit diagonal as
// 1) and compare the routine on its storage with these definitions. They
// share no code with the module.
//
// The element type R is Exact (Gaussian integers: the exact value of the
// integer test data), std::complex<long double> (the value of the parity
// tests' data, in a wider type) or long double (magnitudes, for the error
// bounds of the parity tests: run on |values|, each definition gives the
// sum of the magnitudes of its terms, because ConjR and RealR are then the
// identity and |Re a| <= |a|).
//
// The early returns and the zero factors follow the Reference BLAS, as
// blas2.h and blas3.h state them; the caller passes whether alpha is 0 and
// whether beta is 0 or 1 (taken from the scalar of the call, not from R).
#ifndef IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_REFERENCE_H_
#define IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_REFERENCE_H_

#include <complex>
#include <cstddef>
#include <vector>

#include "blas23_test_support.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"

namespace imce::internal_blas23_test {

inline std::complex<long double> ConjR(const std::complex<long double>& a) {
  return std::conj(a);
}
inline std::complex<long double> RealR(const std::complex<long double>& a) {
  return {a.real(), 0.0L};
}
inline long double ConjR(long double a) { return a; }
inline long double RealR(long double a) { return a; }

// A dense matrix stored by columns, without padding.
template <class R>
struct Dense {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<R> v;

  Dense() = default;
  Dense(index_t r, index_t c)
      : rows(r), cols(c), v(static_cast<std::size_t>(r * c)) {}

  R& operator()(index_t i, index_t j) {
    return v[static_cast<std::size_t>(i + (j * rows))];
  }
  const R& operator()(index_t i, index_t j) const {
    return v[static_cast<std::size_t>(i + (j * rows))];
  }
};

// op(A): A, A^T or A^H (A^H = A^T for real data, whose ConjR keeps it).
template <class R>
Dense<R> Op(Transpose trans, const Dense<R>& a) {
  if (trans == Transpose::kNo) {
    return a;
  }
  Dense<R> t(a.cols, a.rows);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < a.cols; ++j) {
      t(j, i) =
          trans == Transpose::kConjugateTranspose ? ConjR(a(i, j)) : a(i, j);
    }
  }
  return t;
}

// What the scalar factors of a call are.
struct Factors {
  bool alpha_zero = false;
  bool beta_zero = false;
  bool beta_one = false;
};

// y <- beta y + alpha M x (xGEMV and the products of level 2 with M the
// logical op(A)): unchanged when M is empty or alpha = 0 and beta = 1;
// beta y is 0 for beta = 0; the sum is left out for alpha = 0.
// Each definition returns whether it wrote its output (false for an early
// return, which leaves it unchanged).
template <class R>
bool MatVec(const Dense<R>& m, const std::vector<R>& x, R alpha, R beta,
            Factors f, std::vector<R>& y) {
  if (m.rows == 0 || m.cols == 0 || (f.alpha_zero && f.beta_one)) {
    return false;
  }
  for (index_t i = 0; i < m.rows; ++i) {
    R value = f.beta_zero ? R{} : beta * y[static_cast<std::size_t>(i)];
    if (!f.alpha_zero) {
      R sum{};
      for (index_t j = 0; j < m.cols; ++j) {
        sum += m(i, j) * x[static_cast<std::size_t>(j)];
      }
      value += alpha * sum;
    }
    y[static_cast<std::size_t>(i)] = value;
  }
  return true;
}

// C <- beta C + alpha P Q (xGEMM, xSYMM, xHEMM, and xTRMM with beta = 0):
// unchanged when C is empty or beta = 1 and alpha = 0 or the inner
// dimension is 0.
template <class R>
bool MatMul(const Dense<R>& p, const Dense<R>& q, R alpha, R beta, Factors f,
            Dense<R>& c) {
  const index_t k = p.cols;
  if (c.rows == 0 || c.cols == 0 || ((f.alpha_zero || k == 0) && f.beta_one)) {
    return false;
  }
  for (index_t j = 0; j < c.cols; ++j) {
    for (index_t i = 0; i < c.rows; ++i) {
      R value = f.beta_zero ? R{} : beta * c(i, j);
      if (!f.alpha_zero) {
        R sum{};
        for (index_t l = 0; l < k; ++l) {
          sum += p(i, l) * q(l, j);
        }
        value += alpha * sum;
      }
      c(i, j) = value;
    }
  }
  return true;
}

// The rank-1 and rank-2 updates of level 2 on the elements (i, j) of A in
// `region` (the whole matrix for xGER, one triangle otherwise): A <- A +
// alpha x D(y)^T (+ alpha2 y D(x)^T for rank 2), D the conjugate for a
// Hermitian matrix and for xGERC; alpha2 = conj(alpha) for a Hermitian
// matrix, alpha otherwise; for a symmetric or Hermitian rank-1 update,
// y = x. A Hermitian matrix keeps the
// real part of its diagonal. Unchanged when alpha = 0 or A is empty.
struct UpdateKind {
  bool all = false;        // xGER, xGERU, xGERC
  bool upper = true;       // the triangle, when not `all`
  bool conjugate = false;  // D is the conjugate
  bool hermitian = false;  // the diagonal keeps its real part
  bool two = false;        // rank 2
};

template <class R>
bool RankUpdate(UpdateKind kind, R alpha, const std::vector<R>& x,
                const std::vector<R>& y, Factors f, Dense<R>& a) {
  if (f.alpha_zero || a.rows == 0 || a.cols == 0) {
    return false;
  }
  const auto d = [&](const R& v) { return kind.conjugate ? ConjR(v) : v; };
  const R alpha2 = kind.hermitian ? ConjR(alpha) : alpha;
  const std::vector<R>& second = kind.two || kind.all ? y : x;
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      if (!kind.all && (kind.upper ? i > j : i < j)) {
        continue;
      }
      const auto si = static_cast<std::size_t>(i);
      const auto sj = static_cast<std::size_t>(j);
      R term = alpha * x[si] * d(second[sj]);
      if (kind.two) {
        term += alpha2 * y[si] * d(x[sj]);
      }
      if (kind.hermitian && i == j) {
        a(i, j) = RealR(a(i, j)) + RealR(term);
      } else {
        a(i, j) = a(i, j) + term;
      }
    }
  }
  return true;
}

// The rank-k and rank-2k updates of level 3 on one triangle of C, with P
// and Q the logical n x k operands (op(A) and op(B)): C <- beta C + alpha
// P D(Q)^T (+ alpha2 Q D(P)^T for rank 2k), D and alpha2 as in RankUpdate,
// the diagonal of a Hermitian C keeping its real part. Unchanged when C is
// empty or beta = 1 and alpha = 0 or k = 0.
template <class R>
bool RankK(UpdateKind kind, const Dense<R>& p, const Dense<R>& q, R alpha,
           R beta, Factors f, Dense<R>& c) {
  const index_t n = c.rows;
  const index_t k = p.cols;
  if (n == 0 || ((f.alpha_zero || k == 0) && f.beta_one)) {
    return false;
  }
  const auto d = [&](const R& v) { return kind.conjugate ? ConjR(v) : v; };
  const R alpha2 = kind.hermitian ? ConjR(alpha) : alpha;
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (kind.upper ? i > j : i < j) {
        continue;
      }
      R term{};
      if (!f.alpha_zero) {
        R sum1{};
        R sum2{};
        for (index_t l = 0; l < k; ++l) {
          sum1 += p(i, l) * d(q(j, l));
          sum2 += q(i, l) * d(p(j, l));
        }
        term = alpha * sum1;
        if (kind.two) {
          term += alpha2 * sum2;
        }
      }
      const R scaled =
          f.beta_zero
              ? R{}
              : beta * (kind.hermitian && i == j ? RealR(c(i, j)) : c(i, j));
      c(i, j) = kind.hermitian && i == j ? RealR(term) + scaled : term + scaled;
    }
  }
  return true;
}

}  // namespace imce::internal_blas23_test

#endif  // IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_REFERENCE_H_
