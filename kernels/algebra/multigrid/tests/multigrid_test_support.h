// SPDX-License-Identifier: Apache-2.0
// The test support of multigrid (CTX-K-MULTIGRID): CSR matrices from entry
// lists, the model problems, vectors, dense copies of sparse matrices and
// of the matrix a preconditioner applies, and an independent dense
// Galerkin product.
//
// The model problems live on the tensor grid of MultigridGrid (N points per
// direction, h = 1/(N+1), point i_k at (i_k + 1) h, direction 0 fastest):
// the finite-difference operator of -div(a grad u) with zero boundary
// values, the coefficient taken at the face midpoints,
//   (A u)_i = sum_k sum_{s = +-1} a(x_i + s h e_k / 2) (u_i - u_{i+s e_k})
//             / h^2,
// with u = 0 outside the grid. Poisson has a = 1 (the 3-, 5- and 7-point
// Laplacians); the heterogeneous problem has a = 100 in the open cube
// (1/4, 3/4)^d and a = 1 elsewhere (a jump of 100 across its faces). Both
// are symmetric positive definite M-matrices.
#ifndef IMCE_KERNELS_ALGEBRA_MULTIGRID_TESTS_MULTIGRID_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_MULTIGRID_TESTS_MULTIGRID_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/multigrid.h"

namespace imce::multigrid_test {

// One stored entry.
struct Entry {
  index_t row;
  index_t col;
  double value;
};

template <class T>
Array<T, 1> HostVector(const std::vector<double>& values) {
  Result<Array<T, 1>> made = CreateArray<T, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(made.ok());
  for (std::size_t i = 0; i < values.size(); ++i) {
    made->view()(static_cast<index_t>(i)) = static_cast<T>(values[i]);
  }
  return std::move(made).value();
}

template <class T>
std::vector<double> Values(const Array<T, 1>& a) {
  std::vector<double> out(static_cast<std::size_t>(a.extents().extent(0)));
  const auto v = a.view();
  if (v.data() == nullptr) {
    return out;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = static_cast<double>(v(static_cast<index_t>(i)));
  }
  return out;
}

// A CSR matrix with the given entries (row by row, columns increasing).
template <class T>
CsrMatrix<T> Csr(index_t rows, index_t cols, const std::vector<Entry>& e) {
  std::vector<double> offsets(static_cast<std::size_t>(rows) + 1, 0.0);
  std::vector<double> columns;
  std::vector<double> values;
  for (const Entry& x : e) {
    offsets[static_cast<std::size_t>(x.row) + 1] += 1.0;
    columns.push_back(static_cast<double>(x.col));
    values.push_back(x.value);
  }
  for (std::size_t i = 1; i < offsets.size(); ++i) {
    offsets[i] += offsets[i - 1];
  }
  Array<index_t, 1> ao = HostVector<index_t>(offsets);
  Array<index_t, 1> ac = HostVector<index_t>(columns);
  Array<T, 1> av = HostVector<T>(values);
  Result<CsrMatrix<T>> made = MakeCsr<T>(rows, cols, ao, ac, av);
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

// The entries of a dense row-major matrix (a zero is not stored).
inline std::vector<Entry> EntriesOf(index_t rows, index_t cols,
                                    const std::vector<double>& a) {
  std::vector<Entry> e;
  for (index_t i = 0; i < rows; ++i) {
    for (index_t j = 0; j < cols; ++j) {
      const double v = a[static_cast<std::size_t>((i * cols) + j)];
      if (v != 0.0) {
        e.push_back({i, j, v});
      }
    }
  }
  return e;
}

// The dense row-major copy of a CSR matrix, in long double.
template <class T>
std::vector<long double> Dense(const CsrMatrix<T>& m) {
  const auto rows = static_cast<std::size_t>(m.rows());
  const auto cols = static_cast<std::size_t>(m.cols());
  std::vector<long double> d(rows * cols, 0.0L);
  if (m.row_offsets().extent(0) == 0) {
    return d;
  }
  const index_t* o = m.row_offsets().data();
  const index_t* c = m.col_indices().data();
  const T* v = m.values().data();
  for (std::size_t i = 0; i < rows; ++i) {
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      d[(i * cols) + static_cast<std::size_t>(c[k])] =
          static_cast<long double>(v[k]);
    }
  }
  return d;
}

// The dense product A B of row-major matrices (m x k times k x n).
inline std::vector<long double> Product(const std::vector<long double>& a,
                                        const std::vector<long double>& b,
                                        std::size_t m, std::size_t k,
                                        std::size_t n) {
  std::vector<long double> c(m * n, 0.0L);
  for (std::size_t i = 0; i < m; ++i) {
    for (std::size_t l = 0; l < k; ++l) {
      const long double x = a[(i * k) + l];
      if (x == 0.0L) {
        continue;
      }
      for (std::size_t j = 0; j < n; ++j) {
        c[(i * n) + j] += x * b[(l * n) + j];
      }
    }
  }
  return c;
}

// The model problem of the file: dimension d, N points per direction,
// heterogeneous (the jump of 100) or Poisson.
inline std::vector<Entry> ModelProblem(int d, index_t n_side,
                                       bool heterogeneous) {
  const index_t n1 = n_side;
  const index_t n2 = d > 1 ? n_side : 1;
  const index_t n3 = d > 2 ? n_side : 1;
  const double h = 1.0 / static_cast<double>(n_side + 1);
  const auto coefficient = [&](const double* x) {
    bool inside = true;
    for (int k = 0; k < d; ++k) {
      inside = inside && x[k] > 0.25 && x[k] < 0.75;
    }
    return heterogeneous && inside ? 100.0 : 1.0;
  };
  std::vector<Entry> e;
  for (index_t i3 = 0; i3 < n3; ++i3) {
    for (index_t i2 = 0; i2 < n2; ++i2) {
      for (index_t i1 = 0; i1 < n1; ++i1) {
        const index_t row = i1 + (n1 * (i2 + (n2 * i3)));
        const index_t idx[3] = {i1, i2, i3};
        const index_t extent[3] = {n1, n2, n3};
        const index_t stride[3] = {1, n1, n1 * n2};
        std::vector<Entry> r;
        double diagonal = 0.0;
        for (int k = 0; k < d; ++k) {
          for (int s = -1; s <= 1; s += 2) {
            double x[3];
            for (int q = 0; q < 3; ++q) {
              x[q] = static_cast<double>(idx[q] + 1) * h;
            }
            x[k] += 0.5 * s * h;
            const double c = coefficient(x) / (h * h);
            diagonal += c;
            const index_t m = idx[k] + s;
            if (m >= 0 && m < extent[k]) {
              r.push_back({row, row + (s * stride[k]), -c});
            }
          }
        }
        r.push_back({row, row, diagonal});
        std::sort(r.begin(), r.end(),
                  [](const Entry& a, const Entry& b) { return a.col < b.col; });
        e.insert(e.end(), r.begin(), r.end());
      }
    }
  }
  return e;
}

// The order N^d.
inline index_t Order(int d, index_t n_side) {
  index_t n = 1;
  for (int k = 0; k < d; ++k) {
    n *= n_side;
  }
  return n;
}

// A right-hand side with entries in [-1, 1] from a linear congruential
// sequence (deterministic, without structure the problems share).
inline std::vector<double> PseudoRandom(index_t n, std::uint32_t seed) {
  std::vector<double> b(static_cast<std::size_t>(n));
  std::uint32_t s = seed;
  for (double& v : b) {
    s = (s * 1103515245U) + 12345U;
    v = (static_cast<double>((s >> 8U) % 2001U) / 1000.0) - 1.0;
  }
  return b;
}

// The dense matrix a square operator applies (its columns M e_j).
template <class T>
std::vector<long double> DenseOf(const LinearOperator<T>& m) {
  const index_t n = m.rows();
  std::vector<long double> d(static_cast<std::size_t>(n * n), 0.0L);
  Array<T, 1> e = HostVector<T>(std::vector<double>(n, 0.0));
  Array<T, 1> y = HostVector<T>(std::vector<double>(n, 0.0));
  for (index_t j = 0; j < n; ++j) {
    e.view()(j) = T{1};
    EXPECT_TRUE(m.Apply(Transpose::kNo, T{1}, e.view(), T{0}, y.view()).ok());
    e.view()(j) = T{0};
    for (index_t i = 0; i < n; ++i) {
      d[static_cast<std::size_t>((i * n) + j)] =
          static_cast<long double>(y.view()(i));
    }
  }
  return d;
}

// The largest magnitude of a dense matrix.
inline long double MaxAbs(const std::vector<long double>& a) {
  long double m = 0.0L;
  for (const long double v : a) {
    m = std::max(m, std::fabs(v));
  }
  return m;
}

// Whether every entry is finite.
inline bool AllFinite(const std::vector<long double>& a) {
  return std::all_of(a.begin(), a.end(),
                     [](long double v) { return std::isfinite(v); });
}

// The average contraction factor (r_k / r_0)^(1 / k) of a residual
// history with k >= 1 cycles.
inline double AverageFactor(const std::vector<double>& norms) {
  const auto k = static_cast<double>(norms.size() - 1);
  return std::pow(norms.back() / norms.front(), 1.0 / k);
}

// The bitwise equality of two CSR matrices (shape, structure, values).
template <class T>
bool SameBits(const CsrMatrix<T>& a, const CsrMatrix<T>& b) {
  if (a.rows() != b.rows() || a.cols() != b.cols() ||
      a.entries() != b.entries()) {
    return false;
  }
  if (a.row_offsets().extent(0) == 0 || b.row_offsets().extent(0) == 0) {
    return a.row_offsets().extent(0) == b.row_offsets().extent(0);
  }
  for (index_t i = 0; i <= a.rows(); ++i) {
    if (a.row_offsets().data()[i] != b.row_offsets().data()[i]) {
      return false;
    }
  }
  for (index_t k = 0; k < a.entries(); ++k) {
    if (a.col_indices().data()[k] != b.col_indices().data()[k] ||
        std::bit_cast<
            std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>>(
            a.values().data()[k]) !=
            std::bit_cast<std::conditional_t<sizeof(T) == 8, std::uint64_t,
                                             std::uint32_t>>(
                b.values().data()[k])) {
      return false;
    }
  }
  return true;
}

// The bits of a value (for bitwise comparisons).
template <class T>
std::uint64_t BitsOf(T v) {
  return std::bit_cast<
      std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>>(v);
}

// The bits of the elements of a vector.
template <class T>
std::vector<std::uint64_t> BitsOf(const Array<T, 1>& a) {
  std::vector<std::uint64_t> out(
      static_cast<std::size_t>(a.extents().extent(0)));
  const auto v = a.view();
  if (v.data() == nullptr) {
    return out;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = BitsOf(v(static_cast<index_t>(i)));
  }
  return out;
}

// A bitwise copy of a CSR matrix: shape, structure and the bits of its
// values.
struct CsrBits {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<index_t> offsets;
  std::vector<index_t> columns;
  std::vector<std::uint64_t> values;
  bool operator==(const CsrBits&) const = default;
};

template <class T>
CsrBits BitsOf(const CsrMatrix<T>& m) {
  CsrBits b;
  b.rows = m.rows();
  b.cols = m.cols();
  const index_t* o = m.row_offsets().data();
  const index_t* c = m.col_indices().data();
  const T* v = m.values().data();
  if (o != nullptr) {
    b.offsets.assign(o, o + m.rows() + 1);
  }
  for (index_t k = 0; k < m.entries(); ++k) {
    b.columns.push_back(c[k]);
    b.values.push_back(BitsOf(v[k]));
  }
  return b;
}

// Every matrix of a hierarchy (A_l, P_l, R_l), bitwise.
template <class T>
std::vector<CsrBits> BitsOf(const Multigrid<T>& m) {
  std::vector<CsrBits> out;
  for (std::int64_t l = 0; l < m.levels(); ++l) {
    out.push_back(BitsOf(m.matrix(l)));
    out.push_back(BitsOf(m.prolongation(l)));
    out.push_back(BitsOf(m.restriction(l)));
  }
  return out;
}

}  // namespace imce::multigrid_test

#endif  // IMCE_KERNELS_ALGEBRA_MULTIGRID_TESTS_MULTIGRID_TEST_SUPPORT_H_
