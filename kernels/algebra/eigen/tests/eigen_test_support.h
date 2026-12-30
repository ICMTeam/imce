// SPDX-License-Identifier: Apache-2.0
// The test support of the eigensolvers (CTX-K-EIGEN): test matrices with
// spectra known in closed form, their operators, and the checks of
// returned pairs, evaluated in long double from the matrices the tests
// build (never from the code under test).
//
// Matrices (every entry an integer or a dyadic number exact in float):
// - Laplacian(n, c) = c tridiag(-1, 2, -1), eigenvalues
//   c (2 - 2 cos(k pi / (n + 1))), k = 1..n;
// - Mass(n) = tridiag(1, 4, 1), eigenvalues 4 + 2 cos(k pi / (n + 1)) with
//   the same sine eigenvectors as the Laplacian, so the pencil
//   (6 Laplacian, Mass) has the eigenvalues 6 (1 - c_k) / (2 + c_k),
//   c_k = cos(k pi / (n + 1)), and lambda_min(Mass) = 4 - 2 cos(pi/(n+1));
// - Rotated(d) = Q diag(d) Q with Q = I - (2/n) 1 1^T (n a power of 2, Q
//   symmetric orthogonal), eigenvalues d exactly, eigenvectors Q e_i;
// - Similar(D) = S D S^{-1} with S = I + N (N the ones of the first
//   superdiagonal) and S^{-1} = sum_k (-N)^k, exact integers for an
//   integer block-diagonal D whose blocks are 1 x 1 or [[a, -b], [b, a]]
//   (eigenvalues a +- b i); D is normal, so by Bauer-Fike every eigenvalue
//   of A + E lies within kappa_F(S) ||E||_2 of one of A, with
//   kappa_F(S) = ||S||_F ||S^{-1}||_F >= kappa_2(S);
// - Companion(roots): the companion matrix of prod (x - r_i), eigenvalues
//   r_i, eigenvectors the columns of a Vandermonde matrix V (kappa_F(V) is
//   computed below in long double by Gauss-Jordan elimination);
// - Jordan: J_3(mu) and a diagonal part (see nonsymmetric_test.cc).
//
// The checks of a returned pair (lambda, x), with A, B (B = I when not
// given) the exact matrices, k the most nonzeros of a row of A and B,
// u = 2^-24 (float) or 2^-53 (double), all in long double:
//   R = ||A x - lambda B x||_2,  S = || |A||x| + |lambda| |B||x| ||_2,
//   theta = max(tau_a, tau_r |lambda| ||B x||_2),
//   R <= theta (1 + n 2^-52) + (k + 2) u S        (the residual as
//                                                  Apply() rounds it)
//   |rho - R| <= (k + 2) u S + n 2^-52 R          (the reported residual)
//   |x^H B x - 1| <= 4 n u                        (normalisation)
// and the sign rule: for a real vector (every imaginary part 0) the rounded
// comparison of eigen.h, evaluated in double as stated there (M the largest
// magnitude, t = fl(M * (1 - 2^-10)) by one double multiplication; the
// element of least index with magnitude at least t is positive); for a complex
// one only a property of the returned vector is checked (the final rotation's
// rounding moves each modulus by less than a relative 2^-20, and which element
// was chosen before it is not claimed): some element of modulus at least (1 -
// 2^-10)(1 - 2^-20) M is real and positive and every element before it has
// modulus below (1 - 2^-10)(1 + 2^-20) M.
#ifndef IMCE_KERNELS_ALGEBRA_EIGEN_TESTS_EIGEN_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_EIGEN_TESTS_EIGEN_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::internal_eigen_test {

using ScalarTypes = ::testing::Types<float, double>;
using Cx = std::complex<long double>;

template <class T>
constexpr long double Unit() {
  return std::same_as<T, float> ? 0x1p-24L : 0x1p-53L;
}

inline std::size_t Z(index_t i) { return static_cast<std::size_t>(i); }

// --------------------------------------------------------------- matrices

// A dense n x n matrix by columns, entries exact in float.
struct Matrix {
  index_t n = 0;
  std::vector<double> a;

  explicit Matrix(index_t order = 0) : n(order), a(Z(order * order), 0.0) {}
  double& operator()(index_t i, index_t j) { return a[Z(i + (j * n))]; }
  [[nodiscard]] double at(index_t i, index_t j) const {
    return a[Z(i + (j * n))];
  }
  // The most nonzeros of a row.
  [[nodiscard]] index_t RowNonzeros() const {
    index_t most = 0;
    for (index_t i = 0; i < n; ++i) {
      index_t row = 0;
      for (index_t j = 0; j < n; ++j) {
        row += at(i, j) != 0.0 ? 1 : 0;
      }
      most = std::max(most, row);
    }
    return most;
  }
};

inline Matrix Tridiagonal(index_t n, double sub, double diag, double super) {
  Matrix m(n);
  for (index_t i = 0; i < n; ++i) {
    m(i, i) = diag;
    if (i > 0) {
      m(i, i - 1) = sub;
    }
    if (i + 1 < n) {
      m(i, i + 1) = super;
    }
  }
  return m;
}

inline Matrix Laplacian(index_t n, double c = 1.0) {
  return Tridiagonal(n, -c, 2.0 * c, -c);
}

inline Matrix Mass(index_t n) { return Tridiagonal(n, 1.0, 4.0, 1.0); }

inline Matrix Diagonal(const std::vector<double>& d) {
  Matrix m(static_cast<index_t>(d.size()));
  for (std::size_t i = 0; i < d.size(); ++i) {
    m(static_cast<index_t>(i), static_cast<index_t>(i)) = d[i];
  }
  return m;
}

// Q diag(d) Q, Q = I - (2/n) 1 1^T; exact for the dyadic d used (in
// float too when `in_float`).
inline Matrix Rotated(const std::vector<double>& d, bool in_float = true) {
  const auto n = static_cast<index_t>(d.size());
  long double sum = 0.0L;
  for (double e : d) {
    sum += e;
  }
  const long double w = 2.0L / static_cast<long double>(n);
  Matrix m(n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      long double v = (i == j ? static_cast<long double>(d[Z(i)]) : 0.0L) -
                      (w * (static_cast<long double>(d[Z(i)]) +
                            static_cast<long double>(d[Z(j)]))) +
                      (w * w * sum);
      m(i, j) = static_cast<double>(v);
      EXPECT_EQ(static_cast<long double>(m(i, j)), v) << "not exact";
      if (in_float) {
        EXPECT_EQ(static_cast<double>(static_cast<float>(m(i, j))), m(i, j))
            << "not exact in float";
      }
    }
  }
  return m;
}

// The eigenvector Q e_i of Rotated().
inline std::vector<long double> RotatedVector(index_t n, index_t i) {
  std::vector<long double> v(Z(n), -2.0L / static_cast<long double>(n));
  v[Z(i)] += 1.0L;
  return v;
}

// A block of the block-diagonal D of Similar(): a real eigenvalue (b = 0,
// 1 x 1) or the pair a +- b i (2 x 2).
struct Block {
  double a = 0.0;
  double b = 0.0;
};

inline Matrix BlockDiagonal(const std::vector<Block>& blocks) {
  index_t n = 0;
  for (const Block& k : blocks) {
    n += k.b == 0.0 ? 1 : 2;
  }
  Matrix d(n);
  index_t i = 0;
  for (const Block& k : blocks) {
    d(i, i) = k.a;
    if (k.b != 0.0) {
      d(i + 1, i + 1) = k.a;
      d(i, i + 1) = -k.b;
      d(i + 1, i) = k.b;
      i += 2;
    } else {
      i += 1;
    }
  }
  return d;
}

inline Matrix Product(const Matrix& x, const Matrix& y) {
  Matrix p(x.n);
  for (index_t j = 0; j < x.n; ++j) {
    for (index_t i = 0; i < x.n; ++i) {
      long double s = 0.0L;
      for (index_t l = 0; l < x.n; ++l) {
        s += static_cast<long double>(x.at(i, l)) *
             static_cast<long double>(y.at(l, j));
      }
      p(i, j) = static_cast<double>(s);
    }
  }
  return p;
}

inline Matrix UnitBidiagonal(index_t n) {
  return Tridiagonal(n, 0.0, 1.0, 1.0);
}

inline Matrix UnitBidiagonalInverse(index_t n) {
  Matrix m(n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i <= j; ++i) {
      m(i, j) = ((j - i) % 2 == 0) ? 1.0 : -1.0;
    }
  }
  return m;
}

inline long double Frobenius(const Matrix& m) {
  long double s = 0.0L;
  for (double e : m.a) {
    s += static_cast<long double>(e) * static_cast<long double>(e);
  }
  return std::sqrt(s);
}

// S D S^{-1} (exact integers for an integer D).
inline Matrix Similar(const Matrix& d) {
  return Product(Product(UnitBidiagonal(d.n), d), UnitBidiagonalInverse(d.n));
}

// kappa_F(S) of Similar().
inline long double SimilarKappa(index_t n) {
  return Frobenius(UnitBidiagonal(n)) * Frobenius(UnitBidiagonalInverse(n));
}

// The companion matrix of prod (x - r_i): ones on the subdiagonal and
// -c_0 .. -c_{n-1} in the last column (x^n + c_{n-1} x^{n-1} + ... + c_0).
inline Matrix Companion(const std::vector<double>& roots) {
  const auto n = static_cast<index_t>(roots.size());
  std::vector<long double> c(Z(n + 1), 0.0L);  // monic, c[n] = 1
  c[0] = 1.0L;
  for (index_t k = 0; k < n; ++k) {
    // multiply by (x - r): new[j] = old[j - 1] - r old[j]
    std::vector<long double> next(Z(n + 1), 0.0L);
    for (index_t j = 0; j <= k + 1; ++j) {
      const long double shifted = j > 0 ? c[Z(j - 1)] : 0.0L;
      next[Z(j)] = shifted - (static_cast<long double>(roots[Z(k)]) * c[Z(j)]);
    }
    c = next;
  }
  // c[j] is the coefficient of x^j with c[n] = 1.
  Matrix m(n);
  for (index_t i = 1; i < n; ++i) {
    m(i, i - 1) = 1.0;
  }
  for (index_t i = 0; i < n; ++i) {
    m(i, n - 1) = static_cast<double>(-c[Z(i)]);
    EXPECT_EQ(static_cast<long double>(m(i, n - 1)), -c[Z(i)]);
  }
  return m;
}

// kappa_F(V) for the eigenvector matrix V of Companion(roots): the left
// eigenvectors of a companion matrix C = (ones below, c in the last column)
// are the rows (1, r, ..., r^{n-1}); V^{-1} is that Vandermonde matrix
// scaled, so kappa_F(V) = ||W||_F ||W^{-1}||_F with W the Vandermonde
// matrix of the roots, its inverse by Gauss-Jordan elimination in long
// double.
inline long double CompanionKappa(const std::vector<double>& roots) {
  const auto n = static_cast<index_t>(roots.size());
  std::vector<long double> w(Z(n * n));
  std::vector<long double> inv(Z(n * n), 0.0L);
  for (index_t i = 0; i < n; ++i) {
    long double p = 1.0L;
    for (index_t j = 0; j < n; ++j) {
      w[Z(i + (j * n))] = p;
      p *= static_cast<long double>(roots[Z(i)]);
    }
    inv[Z(i + (i * n))] = 1.0L;
  }
  long double wf = 0.0L;
  for (long double e : w) {
    wf += e * e;
  }
  for (index_t k = 0; k < n; ++k) {
    index_t p = k;
    for (index_t i = k + 1; i < n; ++i) {
      if (std::fabs(w[Z(i + (k * n))]) > std::fabs(w[Z(p + (k * n))])) {
        p = i;
      }
    }
    for (index_t j = 0; j < n; ++j) {
      std::swap(w[Z(k + (j * n))], w[Z(p + (j * n))]);
      std::swap(inv[Z(k + (j * n))], inv[Z(p + (j * n))]);
    }
    const long double pivot = w[Z(k + (k * n))];
    for (index_t j = 0; j < n; ++j) {
      w[Z(k + (j * n))] /= pivot;
      inv[Z(k + (j * n))] /= pivot;
    }
    for (index_t i = 0; i < n; ++i) {
      if (i == k) {
        continue;
      }
      const long double f = w[Z(i + (k * n))];
      for (index_t j = 0; j < n; ++j) {
        w[Z(i + (j * n))] -= f * w[Z(k + (j * n))];
        inv[Z(i + (j * n))] -= f * inv[Z(k + (j * n))];
      }
    }
  }
  long double vf = 0.0L;
  for (long double e : inv) {
    vf += e * e;
  }
  return std::sqrt(wf) * std::sqrt(vf);
}

// The eigenvalues of Laplacian(n, c) in increasing order.
inline std::vector<long double> LaplacianSpectrum(index_t n, long double c) {
  std::vector<long double> s;
  for (index_t k = 1; k <= n; ++k) {
    s.push_back(c *
                (2.0L - (2.0L * std::cos(static_cast<long double>(k) *
                                         std::numbers::pi_v<long double> /
                                         static_cast<long double>(n + 1)))));
  }
  return s;
}

// The eigenvalues of the pencil (6 Laplacian(n), Mass(n)), increasing.
inline std::vector<long double> PencilSpectrum(index_t n) {
  std::vector<long double> s;
  for (index_t k = 1; k <= n; ++k) {
    const long double c =
        std::cos(static_cast<long double>(k) * std::numbers::pi_v<long double> /
                 static_cast<long double>(n + 1));
    s.push_back(6.0L * (1.0L - c) / (2.0L + c));
  }
  return s;
}

inline long double MassMinimum(index_t n) {
  return 4.0L - (2.0L * std::cos(std::numbers::pi_v<long double> /
                                 static_cast<long double>(n + 1)));
}

// --------------------------------------------------------------- order

// The order of eigen.h on exact values (larger key first).
// The order of `method` in these tests: power iteration by magnitude,
// inverse iteration nearest the shift, the others by `other`.
inline EigenWhich WhichFor(EigenMethod method, EigenWhich other) {
  if (method == EigenMethod::kPower) {
    return EigenWhich::kLargestMagnitude;
  }
  if (method == EigenMethod::kInverse) {
    return EigenWhich::kNearestShift;
  }
  return other;
}

inline bool Before(EigenWhich which, long double sigma, Cx a, Cx b) {
  long double ka = 0.0L;
  long double kb = 0.0L;
  bool real_up = false;
  switch (which) {
    case EigenWhich::kLargestMagnitude:
      ka = std::abs(a);
      kb = std::abs(b);
      break;
    case EigenWhich::kLargestReal:
      ka = a.real();
      kb = b.real();
      break;
    case EigenWhich::kSmallestReal:
      ka = -a.real();
      kb = -b.real();
      real_up = true;
      break;
    case EigenWhich::kNearestShift:
      ka = -std::abs(a - sigma);
      kb = -std::abs(b - sigma);
      real_up = true;
      break;
  }
  if (ka != kb) {
    return ka > kb;
  }
  if (a.real() != b.real()) {
    return real_up ? a.real() < b.real() : a.real() > b.real();
  }
  if (std::fabs(a.imag()) != std::fabs(b.imag())) {
    return std::fabs(a.imag()) > std::fabs(b.imag());
  }
  return a.imag() > b.imag();
}

// The `count` most wanted of `spectrum`, in the order of eigen.h.
inline std::vector<Cx> Wanted(std::vector<Cx> spectrum, EigenWhich which,
                              long double sigma, index_t count) {
  std::stable_sort(
      spectrum.begin(), spectrum.end(),
      [which, sigma](Cx x, Cx y) { return Before(which, sigma, x, y); });
  spectrum.resize(Z(count));
  return spectrum;
}

inline std::vector<Cx> Real(const std::vector<long double>& v) {
  std::vector<Cx> c;
  c.reserve(v.size());
  for (long double e : v) {
    c.emplace_back(e, 0.0L);
  }
  return c;
}

// --------------------------------------------------------------- arrays

template <class T>
Array<T, 2> Storage(const Matrix& m) {
  Result<Array<T, 2>> s =
      CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(m.n, m.n));
  EXPECT_TRUE(s.ok());
  for (index_t j = 0; j < m.n; ++j) {
    for (index_t i = 0; i < m.n; ++i) {
      s->view()(i, j) = static_cast<T>(m.at(i, j));
      EXPECT_EQ(static_cast<double>(s->view()(i, j)), m.at(i, j));
    }
  }
  return std::move(s).value();
}

// A dense operator with its storage.
template <class T>
struct Dense {
  Array<T, 2> storage;
  DenseOperator<T> op;

  explicit Dense(const Matrix& m)
      : storage(Storage<T>(m)), op(*MakeDenseOperator<T>(storage.view())) {}
};

template <class T>
Array<T, 1> VectorOf(const std::vector<double>& v) {
  Result<Array<T, 1>> a = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(v.size())));
  EXPECT_TRUE(a.ok());
  for (std::size_t i = 0; i < v.size(); ++i) {
    a->view()(static_cast<index_t>(i)) = static_cast<T>(v[i]);
  }
  return std::move(a).value();
}

// The outputs of a call, with storage, filled with a sentinel.
template <class T>
struct Outputs {
  Array<double, 1> values;
  Array<double, 1> values_imag;
  Array<T, 2> vectors;
  Array<T, 2> vectors_imag;
  Array<double, 1> residuals;

  Outputs(index_t n, index_t k, bool complex)
      : values(*CreateArray<double, 1>(MemorySpace::kHost, *MakeExtents(k))),
        values_imag(*CreateArray<double, 1>(MemorySpace::kHost,
                                            *MakeExtents(complex ? k : 0))),
        vectors(*CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(n, k))),
        vectors_imag(
            *CreateArray<T, 2>(MemorySpace::kHost,
                               *MakeExtents(complex ? n : 0, complex ? k : 0))),
        residuals(
            *CreateArray<double, 1>(MemorySpace::kHost, *MakeExtents(k))) {
    Fill(-7.25);
  }

  void Fill(double v) {
    for (index_t i = 0; i < values.extents().extent(0); ++i) {
      values.view()(i) = v;
      residuals.view()(i) = v;
    }
    for (index_t i = 0; i < values_imag.extents().extent(0); ++i) {
      values_imag.view()(i) = v;
    }
    for (index_t j = 0; j < vectors.extents().extent(1); ++j) {
      for (index_t i = 0; i < vectors.extents().extent(0); ++i) {
        vectors.view()(i, j) = static_cast<T>(v);
      }
    }
    for (index_t j = 0; j < vectors_imag.extents().extent(1); ++j) {
      for (index_t i = 0; i < vectors_imag.extents().extent(0); ++i) {
        vectors_imag.view()(i, j) = static_cast<T>(v);
      }
    }
  }

  [[nodiscard]] EigenOutputs<T> views() const {
    return EigenOutputs<T>{values.view(), values_imag.view(), vectors.view(),
                           vectors_imag.view(), residuals.view()};
  }

  [[nodiscard]] index_t k() const { return values.extents().extent(0); }
  [[nodiscard]] index_t n() const { return vectors.extents().extent(0); }

  // The views are read only where their data() is not null, so that no path
  // reads through a null pointer; an empty imaginary part reads as 0, a
  // missing real part as NaN, which every check rejects.
  [[nodiscard]] Cx lambda(index_t j) const {
    const ArrayView<double, 1> re = values.view();
    const ArrayView<double, 1> im = values_imag.view();
    return {re.data() == nullptr ? std::numeric_limits<long double>::quiet_NaN()
                                 : static_cast<long double>(re(j)),
            im.data() == nullptr || im.extent(0) == 0
                ? 0.0L
                : static_cast<long double>(im(j))};
  }
  [[nodiscard]] std::vector<Cx> vector(index_t j) const {
    const ArrayView<T, 2> re = vectors.view();
    const ArrayView<T, 2> im = vectors_imag.view();
    std::vector<Cx> x(Z(n()));
    for (index_t i = 0; i < n(); ++i) {
      x[Z(i)] = Cx(re.data() == nullptr
                       ? std::numeric_limits<long double>::quiet_NaN()
                       : static_cast<long double>(re(i, j)),
                   im.data() == nullptr || im.extent(0) == 0
                       ? 0.0L
                       : static_cast<long double>(im(i, j)));
    }
    return x;
  }
};

// One call of SolveEigen() with fresh outputs.
template <class T>
struct Call {
  Status status;
  EigenReport report;
  Outputs<T> out;
};

template <class T>
Call<T> Solve(const LinearOperator<T>& a, const EigenOptions<T>& o,
              bool complex) {
  Outputs<T> out(a.rows(), o.count, complex);
  EigenReport report;
  Status status = SolveEigen<T>(a, o, out.views(), report);
  return Call<T>{std::move(status), report, std::move(out)};
}

// --------------------------------------------------------------- checks

inline std::vector<Cx> Multiply(const Matrix& a, const std::vector<Cx>& x) {
  std::vector<Cx> y(Z(a.n), Cx(0.0L, 0.0L));
  for (index_t j = 0; j < a.n; ++j) {
    for (index_t i = 0; i < a.n; ++i) {
      y[Z(i)] += static_cast<long double>(a.at(i, j)) * x[Z(j)];
    }
  }
  return y;
}

inline std::vector<long double> AbsMultiply(const Matrix& a,
                                            const std::vector<Cx>& x) {
  std::vector<long double> y(Z(a.n), 0.0L);
  for (index_t j = 0; j < a.n; ++j) {
    for (index_t i = 0; i < a.n; ++i) {
      y[Z(i)] +=
          std::fabs(static_cast<long double>(a.at(i, j))) * std::abs(x[Z(j)]);
    }
  }
  return y;
}

inline long double Norm(const std::vector<Cx>& x) {
  long double s = 0.0L;
  for (const Cx& e : x) {
    s += std::norm(e);
  }
  return std::sqrt(s);
}

// What the checks found for one pair.
struct Checked {
  long double r = 0.0L;      // R
  long double s = 0.0L;      // S
  long double scale = 0.0L;  // ||B x||_2
};

// The sign rule of the file comment on vector x.
inline bool SignRule(const std::vector<Cx>& x) {
  long double largest = 0.0L;
  for (const Cx& e : x) {
    largest = std::max(largest, std::abs(e));
  }
  const bool real = std::all_of(x.begin(), x.end(),
                                [](const Cx& e) { return e.imag() == 0.0L; });
  if (real) {
    // The elements are float or double values, exact in double; the
    // threshold is the one double multiplication the rule states.
    const double t = static_cast<double>(largest) * (1.0 - 0x1p-10);
    for (const Cx& e : x) {
      if (std::fabs(static_cast<double>(e.real())) >= t) {
        return e.real() > 0.0L;  // the element of least index at t
      }
    }
    return false;
  }
  const long double slack = 0x1p-20L;
  const long double bar = largest * (1.0L - 0x1p-10L);
  for (const Cx& e : x) {
    const long double m = std::abs(e);
    if (m >= bar * (1.0L - slack) && e.real() > 0.0L && e.imag() == 0.0L) {
      return true;  // the sign element
    }
    if (m >= bar * (1.0L + slack)) {
      return false;
    }
  }
  return false;
}

// The checks of the file comment for pair j of `out` (B null: B = I).
// With `converged` false the residual bound R <= theta is not required
// (a pair returned by a call that did not converge).
template <class T>
::testing::AssertionResult CheckPair(const Matrix& a, const Matrix* b,
                                     const Outputs<T>& out, index_t j,
                                     double tau_r, double tau_a,
                                     Checked* found = nullptr,
                                     bool converged = true) {
  const index_t n = a.n;
  const Cx lambda = out.lambda(j);
  const std::vector<Cx> x = out.vector(j);
  if (!std::isfinite(lambda.real()) || !std::isfinite(lambda.imag())) {
    return ::testing::AssertionFailure() << "lambda " << j << " not finite";
  }
  for (const Cx& e : x) {
    if (!std::isfinite(e.real()) || !std::isfinite(e.imag())) {
      return ::testing::AssertionFailure() << "vector " << j << " not finite";
    }
  }
  const std::vector<Cx> ax = Multiply(a, x);
  const std::vector<Cx> bx = b == nullptr ? x : Multiply(*b, x);
  const std::vector<long double> aax = AbsMultiply(a, x);
  const std::vector<long double> abx =
      b == nullptr ? std::vector<long double>() : AbsMultiply(*b, x);
  long double rr = 0.0L;
  long double ss = 0.0L;
  Cx xbx(0.0L, 0.0L);
  for (index_t i = 0; i < n; ++i) {
    const Cx ri = ax[Z(i)] - (lambda * bx[Z(i)]);
    rr += std::norm(ri);
    const long double si =
        aax[Z(i)] +
        (std::abs(lambda) * (b == nullptr ? std::abs(x[Z(i)]) : abx[Z(i)]));
    ss += si * si;
    xbx += std::conj(x[Z(i)]) * bx[Z(i)];
  }
  const long double r = std::sqrt(rr);
  const long double s = std::sqrt(ss);
  const long double scale = Norm(bx);
  const long double k = static_cast<long double>(
      std::max(a.RowNonzeros(), b == nullptr ? 1 : b->RowNonzeros()));
  const long double u = Unit<T>();
  const long double nn = static_cast<long double>(n);
  const long double theta =
      std::max(static_cast<long double>(tau_a),
               static_cast<long double>(tau_r) * std::abs(lambda) * scale);
  if (found != nullptr) {
    *found = Checked{r, s, scale};
  }
  if (converged &&
      !(r <= (theta * (1.0L + (nn * 0x1p-52L))) + ((k + 2.0L) * u * s))) {
    return ::testing::AssertionFailure()
           << "pair " << j << ": residual " << static_cast<double>(r)
           << " above theta " << static_cast<double>(theta) << " + "
           << static_cast<double>((k + 2.0L) * u * s);
  }
  const auto rho = static_cast<long double>(out.residuals.view()(j));
  if (!(std::fabs(rho - r) <= ((k + 2.0L) * u * s) + (nn * 0x1p-52L * r))) {
    return ::testing::AssertionFailure()
           << "pair " << j << ": reported residual " << static_cast<double>(rho)
           << " vs " << static_cast<double>(r);
  }
  if (!(std::abs(xbx - 1.0L) <= 4.0L * nn * u)) {
    return ::testing::AssertionFailure()
           << "pair " << j
           << ": x^H B x - 1 = " << static_cast<double>(std::abs(xbx - 1.0L));
  }
  if (!SignRule(x)) {
    return ::testing::AssertionFailure()
           << "pair " << j << ": the sign element is not real and positive";
  }
  return ::testing::AssertionSuccess();
}

// A whole call: every pair passes CheckPair() but the residual bound (the
// reported residual rho_j within its allowance of R_j), the pairs that
// converged are those with rho_j <= theta_j, theta_j = max(tau_a, tau_r
// |lambda_j| ||B x_j||_2) evaluated here in long double from the exact
// matrices, EigenReport::converged is their number, and the status is OK
// exactly when all k converged. A rho_j within (k + 2) u + n 2^-52 of
// theta_j (relative), where the rounding of ||B x_j||_2 could decide, is
// reported as a failure, so no test relies on such a case.
template <class T>
::testing::AssertionResult CheckCall(const Matrix& a, const Matrix* b,
                                     const Outputs<T>& out,
                                     const Status& status,
                                     const EigenReport& report, double tau_r,
                                     double tau_a) {
  index_t converged = 0;
  const long double k = static_cast<long double>(
      std::max(a.RowNonzeros(), b == nullptr ? 1 : b->RowNonzeros()));
  for (index_t j = 0; j < out.k(); ++j) {
    Checked c;
    ::testing::AssertionResult pair =
        CheckPair<T>(a, b, out, j, tau_r, tau_a, &c, false);
    if (!pair) {
      return pair;
    }
    const auto rho = static_cast<long double>(out.residuals.view()(j));
    const long double theta = std::max(
        static_cast<long double>(tau_a),
        static_cast<long double>(tau_r) * std::abs(out.lambda(j)) * c.scale);
    const long double slack =
        ((k + 2.0L) * Unit<T>() + (static_cast<long double>(a.n) * 0x1p-52L)) *
        theta;
    if (theta > 0.0L && std::fabs(rho - theta) <= slack) {
      return ::testing::AssertionFailure()
             << "pair " << j << ": rho is within rounding of theta";
    }
    converged += rho <= theta ? 1 : 0;
  }
  if (report.converged != converged) {
    return ::testing::AssertionFailure()
           << "converged " << report.converged << ", expected " << converged;
  }
  if (status.ok() != (converged == out.k())) {
    return ::testing::AssertionFailure() << "status " << status.message();
  }
  return ::testing::AssertionSuccess();
}

// Every pair checked, sorted in the order of eigen.h, and each eigenvalue
// within `factor` R_j (+ 8 u |mu_j|, the rounding of an exact eigenvalue)
// of the j-th wanted exact eigenvalue mu_j.
template <class T>
::testing::AssertionResult CheckAll(const Matrix& a, const Matrix* b,
                                    const Outputs<T>& out,
                                    const std::vector<Cx>& wanted,
                                    EigenWhich which, double sigma,
                                    double tau_r, double tau_a,
                                    long double factor) {
  index_t first = 0;  // the first member of the previous group
  for (index_t j = 0; j < out.k(); ++j) {
    Checked c;
    ::testing::AssertionResult pair =
        CheckPair<T>(a, b, out, j, tau_r, tau_a, &c);
    if (!pair) {
      return pair;
    }
    const Cx mu = wanted[Z(j)];
    const long double bound =
        (factor * c.r * (1.0L + 0x1p-30L)) + (8.0L * Unit<T>() * std::abs(mu));
    if (!(std::abs(out.lambda(j) - mu) <= bound)) {
      return ::testing::AssertionFailure()
             << "pair " << j << ": lambda ("
             << static_cast<double>(out.lambda(j).real()) << ", "
             << static_cast<double>(out.lambda(j).imag()) << ") is not within "
             << static_cast<double>(bound) << " of the wanted ("
             << static_cast<double>(mu.real()) << ", "
             << static_cast<double>(mu.imag()) << ")";
    }
    // The order of eigen.h, a conjugate pair (+ first, exact conjugates
    // adjacent) as a unit placed by its first member.
    const bool second = j > 0 && out.lambda(j - 1).imag() > 0.0L &&
                        out.lambda(j) == std::conj(out.lambda(j - 1));
    if (second) {
      continue;
    }
    if (j > 0 && Before(which, static_cast<long double>(sigma), out.lambda(j),
                        out.lambda(first))) {
      return ::testing::AssertionFailure()
             << "pairs " << first << " and " << j << " are out of order";
    }
    first = j;
  }
  return ::testing::AssertionSuccess();
}

// max |x_i^T B x_j - delta_ij| over the returned real vectors.
template <class T>
long double Orthogonality(const Matrix* b, const Outputs<T>& out) {
  long double worst = 0.0L;
  std::vector<std::vector<Cx>> bx;
  for (index_t j = 0; j < out.k(); ++j) {
    const std::vector<Cx> x = out.vector(j);
    bx.push_back(b == nullptr ? x : Multiply(*b, x));
  }
  for (index_t i = 0; i < out.k(); ++i) {
    const std::vector<Cx> xi = out.vector(i);
    for (index_t j = 0; j < out.k(); ++j) {
      Cx d(0.0L, 0.0L);
      for (index_t e = 0; e < out.n(); ++e) {
        d += std::conj(xi[Z(e)]) * bx[Z(j)][Z(e)];
      }
      worst = std::max(worst, std::abs(d - (i == j ? 1.0L : 0.0L)));
    }
  }
  return worst;
}

}  // namespace imce::internal_eigen_test

#endif  // IMCE_KERNELS_ALGEBRA_EIGEN_TESTS_EIGEN_TEST_SUPPORT_H_
