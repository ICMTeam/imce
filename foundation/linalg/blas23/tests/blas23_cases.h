// SPDX-License-Identifier: Apache-2.0
// The cases of the exact tests of foundation/linalg/blas23 (CTX-F-BLAS23):
// the scalar factors, the dense logical matrices drawn from small
// integers, and their storage in the forms the routines take (a full matrix
// with only a triangle set, band storage, a packed triangle), every other
// element of the operand's memory being NaN.
#ifndef IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_CASES_H_
#define IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_CASES_H_

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "blas23_reference.h"
#include "blas23_test_support.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"

namespace imce::internal_blas23_test {

// The scalar factors of a call.
struct Scalars {
  Exact alpha;
  Exact beta;

  [[nodiscard]] Factors Flags() const {
    return {alpha == Exact{}, beta == Exact{}, beta == Exact{1, 0}};
  }
  [[nodiscard]] std::string Name() const {
    return "alpha=(" + std::to_string(alpha.re) + "," +
           std::to_string(alpha.im) + ") beta=(" + std::to_string(beta.re) +
           "," + std::to_string(beta.im) + ")";
  }
};

// The factors the tests use: alpha and beta general, beta = 0 (the output
// is NaN on entry and must not be read), alpha = 0 with beta general and
// with beta = 1 (an early return), beta = 1; and, for a complex type
// unless only real factors are allowed, complex factors.
template <class T>
std::vector<Scalars> ScalarCases(bool real_only = false) {
  std::vector<Scalars> cases{{{2, 0}, {-1, 0}},
                             {{1, 0}, {0, 0}},
                             {{0, 0}, {3, 0}},
                             {{0, 0}, {1, 0}},
                             {{-1, 0}, {1, 0}}};
  if (ComplexBlasScalar<T> && !real_only) {
    cases.push_back({{1, 2}, {0, -1}});
    cases.push_back({{0, 1}, {0, 0}});
  }
  return cases;
}

// A dense rows x cols matrix of small integers for the type T.
template <class T>
Dense<Exact> DrawDense(Draw& draw, index_t rows, index_t cols) {
  Dense<Exact> a(rows, cols);
  for (Exact& v : a.v) {
    v = draw.Value<T>();
  }
  return a;
}

template <class T>
std::vector<Exact> DrawVector(Draw& draw, index_t n) {
  std::vector<Exact> x(static_cast<std::size_t>(n));
  for (Exact& v : x) {
    v = draw.Value<T>();
  }
  return x;
}

// A vector image holding `x`.
template <class T>
VectorImage<T> VectorOfValues(const std::vector<Exact>& x, index_t inc) {
  VectorImage<T> image(static_cast<index_t>(x.size()), inc);
  for (std::size_t i = 0; i < x.size(); ++i) {
    image[static_cast<index_t>(i)] = FromExact<T>(x[i]);
  }
  return image;
}

// A matrix image holding `a` in full, with `padding` rows of NaN below it.
template <class T>
MatrixImage<T> MatrixOfValues(const Dense<Exact>& a, index_t padding) {
  MatrixImage<T> image(a.rows, a.cols, padding);
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      image(i, j) = FromExact<T>(a(i, j));
    }
  }
  return image;
}

// Whether (i, j) lies in the triangle and in the band of k off-diagonals.
inline bool InTriangle(bool upper, index_t k, index_t i, index_t j) {
  return upper ? (i <= j && j - i <= k) : (i >= j && i - j <= k);
}

// A symmetric (Hermitian, with a real diagonal) n x n matrix of small
// integers with k off-diagonals (k >= n - 1 for a full one).
template <class T>
Dense<Exact> DrawSymmetric(Draw& draw, index_t n, index_t k, bool hermitian) {
  Dense<Exact> a(n, n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i <= j; ++i) {
      if (j - i > k) {
        continue;
      }
      Exact v = draw.Value<T>();
      if (i == j && hermitian) {
        v.im = 0;
      }
      a(i, j) = v;
      a(j, i) = hermitian ? ConjR(v) : v;
    }
  }
  return a;
}

// The imaginary part of a Hermitian diagonal element made NaN, which the
// routines must neither read nor keep (the real part stays).
template <class T>
T WithNaNImaginaryPart(const T& value) {
  if constexpr (ComplexBlasScalar<T>) {
    using R = typename T::value_type;
    return T(value.real(), std::numeric_limits<R>::quiet_NaN());
  } else {
    return value;
  }
}

// The stored element (i, j) of the triangle of `a`: on the diagonal of a
// Hermitian matrix the imaginary part is NaN.
template <class T>
T StoredElement(const Dense<Exact>& a, bool hermitian, index_t i, index_t j) {
  const T v = FromExact<T>(a(i, j));
  return hermitian && i == j ? WithNaNImaginaryPart(v) : v;
}

// The image of an operand that the call must not read when `unread`
// holds (alpha = 0): then NaN throughout, so that reading it shows.
template <class T>
std::vector<T> Poisoned(std::vector<T> image, bool unread) {
  if (unread) {
    std::fill(image.begin(), image.end(), NotANumber<T>());
  }
  return image;
}
template <class T>
MatrixImage<T> Poisoned(MatrixImage<T> image, bool unread) {
  image.image = Poisoned(std::move(image.image), unread);
  return image;
}
template <class T>
VectorImage<T> Poisoned(VectorImage<T> image, bool unread) {
  image.image = Poisoned(std::move(image.image), unread);
  return image;
}

// The triangle of `a` in full storage (the other triangle NaN).
template <class T>
MatrixImage<T> TriangleImage(const Dense<Exact>& a, bool upper, bool hermitian,
                             index_t padding) {
  MatrixImage<T> image(a.rows, a.cols, padding);
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      if (InTriangle(upper, a.rows, i, j)) {
        image(i, j) = StoredElement<T>(a, hermitian, i, j);
      }
    }
  }
  return image;
}

// The triangle and band of k off-diagonals of `a` (n x n) in band storage
// of k + 1 + extra rows (the main diagonal in row k for the upper, row 0
// for the lower triangle).
template <class T>
MatrixImage<T> BandTriangleImage(const Dense<Exact>& a, bool upper, index_t k,
                                 bool hermitian, index_t extra,
                                 index_t padding) {
  const index_t n = a.rows;
  MatrixImage<T> image(k + 1 + extra, n, padding);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (InTriangle(upper, k, i, j)) {
        image(upper ? k + i - j : i - j, j) =
            StoredElement<T>(a, hermitian, i, j);
      }
    }
  }
  return image;
}

// The triangle of `a` (n x n) as a packed triangle.
template <class T>
std::vector<T> PackedImage(const Dense<Exact>& a, bool upper, bool hermitian) {
  const index_t n = a.rows;
  std::vector<T> image(static_cast<std::size_t>(n > 0 ? n * (n + 1) / 2 : 1),
                       NotANumber<T>());
  index_t offset = 0;
  for (index_t j = 0; j < n; ++j) {
    const index_t first = upper ? 0 : j;
    const index_t last = upper ? j : n - 1;
    for (index_t i = first; i <= last; ++i) {
      image[static_cast<std::size_t>(offset++)] =
          StoredElement<T>(a, hermitian, i, j);
    }
  }
  return image;
}

// The general band matrix m x n with kl sub- and ku superdiagonals of `a`
// (zero outside the band) in band storage of kl + ku + 1 + extra rows.
template <class T>
MatrixImage<T> GeneralBandImage(const Dense<Exact>& a, index_t kl, index_t ku,
                                index_t extra, index_t padding) {
  MatrixImage<T> image(kl + ku + 1 + extra, a.cols, padding);
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      if (i - j <= kl && j - i <= ku) {
        image(ku + i - j, j) = FromExact<T>(a(i, j));
      }
    }
  }
  return image;
}

inline const char* Name(Transpose trans) {
  switch (trans) {
    case Transpose::kNo:
      return "N";
    case Transpose::kTranspose:
      return "T";
    case Transpose::kConjugateTranspose:
      return "C";
  }
  return "?";
}

inline const std::vector<Transpose>& AllTransposes() {
  static const std::vector<Transpose> all{Transpose::kNo, Transpose::kTranspose,
                                          Transpose::kConjugateTranspose};
  return all;
}

}  // namespace imce::internal_blas23_test

#endif  // IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_CASES_H_
