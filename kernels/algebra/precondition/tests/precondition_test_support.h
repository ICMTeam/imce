// SPDX-License-Identifier: Apache-2.0
// The test support of the preconditioners (CTX-K-PRECOND): CSR matrices
// built from dense fixtures or entry lists, the dense matrix a
// preconditioner applies (its columns M e_j through Apply()), and the
// comparison with an exact reference matrix.
//
// The expected matrices come from tests/references/precondition_cases.py
// (exact rational arithmetic, no IMCE code) through precondition_cases.h.
// A computed M matches a reference R when every entry satisfies
//   |M_ij - R_ij| <= tol * max_kl |R_kl|,
// tol = 2^-40 for double and 2^-16 for float, and every entry is finite.
#ifndef IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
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
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "precondition_cases.h"

namespace imce::precondition_test {

// The tolerance of a match, relative to the largest reference entry.
template <class T>
constexpr double Tolerance() {
  return sizeof(T) == 8 ? 0x1p-40 : 0x1p-16;
}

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
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = static_cast<double>(a.view()(static_cast<index_t>(i)));
  }
  return out;
}

// A CSR matrix of order n with the given entries (row by row, columns
// increasing; stored zeros allowed).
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

// The entries of a dense matrix by rows (a zero is not stored).
inline std::vector<Entry> EntriesOf(index_t n, std::span<const double> a) {
  std::vector<Entry> e;
  for (index_t i = 0; i < n; ++i) {
    for (index_t j = 0; j < n; ++j) {
      const double v = a[static_cast<std::size_t>((i * n) + j)];
      if (v != 0.0) {
        e.push_back({i, j, v});
      }
    }
  }
  return e;
}

inline const precondition_cases::Fixture& FixtureNamed(const std::string& s) {
  for (const auto& f : precondition_cases::Fixtures()) {
    if (s == f.name) {
      return f;
    }
  }
  ADD_FAILURE() << "no fixture " << s;
  return precondition_cases::Fixtures().front();
}

template <class T>
CsrMatrix<T> FixtureMatrix(const std::string& name) {
  const auto& f = FixtureNamed(name);
  return Csr<T>(f.n, f.n, EntriesOf(f.n, f.a));
}

// M by rows (n * n), from M e_j = Apply(kNo, 1, e_j, 0, y).
template <class T>
std::vector<double> DenseOf(const LinearOperator<T>& m) {
  const index_t n = m.rows();
  std::vector<double> out(static_cast<std::size_t>(n * n), 0.0);
  for (index_t j = 0; j < n; ++j) {
    std::vector<double> unit(static_cast<std::size_t>(n), 0.0);
    unit[static_cast<std::size_t>(j)] = 1.0;
    Array<T, 1> x = HostVector<T>(unit);
    Array<T, 1> y = HostVector<T>(std::vector<double>(unit.size(), 0.0));
    const Status applied =
        m.Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view());
    EXPECT_TRUE(applied.ok()) << applied.message();
    for (index_t i = 0; i < n; ++i) {
      out[static_cast<std::size_t>((i * n) + j)] =
          static_cast<double>(y.view()(i));
    }
  }
  return out;
}

inline double MaxAbs(std::span<const double> r) {
  double m = 0.0;
  for (const double v : r) {
    m = std::fabs(v) > m ? std::fabs(v) : m;
  }
  return m;
}

// Every entry finite and within tol * max |R| of R.
template <class T>
void ExpectMatches(const std::vector<double>& m, std::span<const double> r,
                   const std::string& what) {
  ASSERT_EQ(m.size(), r.size()) << what;
  const double bound = Tolerance<T>() * MaxAbs(r);
  for (std::size_t k = 0; k < r.size(); ++k) {
    ASSERT_TRUE(std::isfinite(m[k])) << what << " entry " << k;
    EXPECT_LE(std::fabs(m[k] - r[k]), bound)
        << what << " entry " << k << ": " << m[k] << " vs " << r[k];
  }
}

// |M_ij - M_ji| <= tol * max |R| for every i, j, R the exact reference
// (not the computed M, which must not set its own tolerance).
template <class T>
void ExpectSymmetric(const std::vector<double>& m, index_t n,
                     std::span<const double> r, const std::string& what) {
  const double bound = Tolerance<T>() * MaxAbs(r);
  for (index_t i = 0; i < n; ++i) {
    for (index_t j = 0; j < i; ++j) {
      const double a = m[static_cast<std::size_t>((i * n) + j)];
      const double b = m[static_cast<std::size_t>((j * n) + i)];
      EXPECT_LE(std::fabs(a - b), bound)
          << what << " (" << i << ", " << j << ")";
    }
  }
}

}  // namespace imce::precondition_test

#endif  // IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_TEST_SUPPORT_H_
