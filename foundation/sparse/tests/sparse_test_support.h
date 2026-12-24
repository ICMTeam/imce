// SPDX-License-Identifier: Apache-2.0
// The test support of foundation/sparse (CTX-F-SPARSE): the spaces a call
// can run in in this build, host arrays made from std::vector and copies
// between the spaces, the exact Gaussian-integer arithmetic of the
// references, a small deterministic generator, and the reference
// definitions of the matrices and routines on dense matrices.
//
// A CUDA build of the tests (IMCE_SPARSE_REQUIRE_DEVICE, compiled by nvcc)
// requires the device. Any other build must refuse the device with
// kUnavailable.
#ifndef IMCE_FOUNDATION_SPARSE_TESTS_SPARSE_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_SPARSE_TESTS_SPARSE_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"

namespace imce::internal_sparse_test {

#ifdef IMCE_SPARSE_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

// The scalar types of the module.
using ScalarTypes =
    ::testing::Types<float, double, Complex<float>, Complex<double>>;

template <class T>
inline constexpr bool kComplex =
    std::is_same_v<T, Complex<float>> || std::is_same_v<T, Complex<double>>;

// Every space that must work in this build.
inline std::vector<MemorySpace> Spaces() {
  std::vector<MemorySpace> spaces{MemorySpace::kHost};
  if (kDeviceBuild) {
    spaces.push_back(MemorySpace::kDevice);
  }
  return spaces;
}

inline std::string SpaceName(MemorySpace space) {
  return space == MemorySpace::kHost ? "host" : "device";
}

// --------------------------------------------------- exact arithmetic

// A Gaussian integer re + i im, the exact value of the test data: the
// inputs are small integers, so every partial result of the routines is an
// integer of magnitude far below 2^24 and is computed exactly in float and
// double by any order of the operations (fused or not). Real types use
// im = 0.
struct Exact {
  std::int64_t re = 0;
  std::int64_t im = 0;

  friend Exact operator+(Exact a, Exact b) {
    return {a.re + b.re, a.im + b.im};
  }
  friend Exact operator-(Exact a, Exact b) {
    return {a.re - b.re, a.im - b.im};
  }
  friend Exact operator*(Exact a, Exact b) {
    return {(a.re * b.re) - (a.im * b.im), (a.re * b.im) + (a.im * b.re)};
  }
  Exact& operator+=(Exact b) {
    *this = *this + b;
    return *this;
  }
  friend bool operator==(Exact a, Exact b) = default;
  [[nodiscard]] bool zero() const { return re == 0 && im == 0; }
};

inline Exact Conj(Exact a) { return {a.re, -a.im}; }

// The value of `e` in T (the imaginary part dropped for a real type, where
// the data have none).
template <class T>
T ToScalar(Exact e) {
  if constexpr (kComplex<T>) {
    using R = decltype(T{}.real());
    return T(static_cast<R>(e.re), static_cast<R>(e.im));
  } else {
    return static_cast<T>(e.re);
  }
}

// Whether `value` is exactly `e`.
template <class T>
bool Equals(T value, Exact e) {
  if constexpr (kComplex<T>) {
    using R = decltype(T{}.real());
    return value.real() == static_cast<R>(e.re) &&
           value.imag() == static_cast<R>(e.im);
  } else {
    return value == static_cast<T>(e.re);
  }
}

template <class T>
std::string Show(T value) {
  if constexpr (kComplex<T>) {
    return "(" + std::to_string(value.real()) + "," +
           std::to_string(value.imag()) + ")";
  } else {
    return std::to_string(value);
  }
}

inline std::string Show(Exact e) {
  return "(" + std::to_string(e.re) + "," + std::to_string(e.im) + ")";
}

// ------------------------------------------------------- generator

// A small linear congruential generator (Knuth's MMIX constants), the same
// sequence with every compiler and standard library.
class Generator {
 public:
  explicit Generator(std::uint64_t seed) : state_(seed) {}
  std::uint64_t Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    return state_ >> 11;
  }
  // An integer in [low, high].
  std::int64_t Int(std::int64_t low, std::int64_t high) {
    const auto span = static_cast<std::uint64_t>(high - low + 1);
    return low + static_cast<std::int64_t>(Next() % span);
  }
  // A real in [0, 1).
  double Unit() { return static_cast<double>(Next() >> 11) * 0x1.0p-42; }

 private:
  std::uint64_t state_;
};

// A small Gaussian integer, nonzero; real for a real type.
template <class T>
Exact SmallValue(Generator& g) {
  Exact e{0, 0};
  while (e.zero()) {
    e.re = g.Int(-4, 4);
    e.im = kComplex<T> ? g.Int(-4, 4) : 0;
  }
  return e;
}

// ----------------------------------------------------- dense references

// A dense m x n matrix of exact values, element (i, j) at i * cols + j.
struct Dense {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<Exact> data;

  Dense(index_t m, index_t n)
      : rows(m), cols(n), data(static_cast<std::size_t>(m * n)) {}
  Exact& operator()(index_t i, index_t j) {
    return data[static_cast<std::size_t>((i * cols) + j)];
  }
  Exact operator()(index_t i, index_t j) const {
    return data[static_cast<std::size_t>((i * cols) + j)];
  }
  friend bool operator==(const Dense& a, const Dense& b) = default;
};

// The entries of a sparse matrix in a format-neutral list: one (row,
// column, value) per stored entry, in storage order.
struct Entry {
  index_t row = 0;
  index_t col = 0;
  Exact value;
  friend bool operator==(const Entry& a, const Entry& b) = default;
};

// The dense matrix that a list of entries means (duplicates summed).
inline Dense DenseOf(index_t m, index_t n, const std::vector<Entry>& entries) {
  Dense d(m, n);
  for (const Entry& e : entries) {
    d(e.row, e.col) += e.value;
  }
  return d;
}

// Reference products and sums on dense matrices.
inline Dense Multiply(const Dense& a, const Dense& b) {
  Dense c(a.rows, b.cols);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < b.cols; ++j) {
      for (index_t k = 0; k < a.cols; ++k) {
        c(i, j) += a(i, k) * b(k, j);
      }
    }
  }
  return c;
}

inline Dense Transposed(const Dense& a, bool conjugate) {
  Dense t(a.cols, a.rows);
  for (index_t i = 0; i < a.rows; ++i) {
    for (index_t j = 0; j < a.cols; ++j) {
      t(j, i) = conjugate ? Conj(a(i, j)) : a(i, j);
    }
  }
  return t;
}

// ------------------------------------------------------------- arrays

// A host array holding `values`.
template <class U>
Array<U, 1> HostArray(const std::vector<U>& values) {
  Result<Array<U, 1>> made = CreateArray<U>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  EXPECT_TRUE(made.ok());
  U* data = made->view().data();
  for (std::size_t i = 0; i < values.size(); ++i) {
    data[i] = values[i];
  }
  return std::move(made).value();
}

// A copy of `source` in `space`, in the layout of `source` (left or
// right).
template <class U, rank_t Rank>
Array<U, Rank> Placed(const Array<U, Rank>& source, MemorySpace space) {
  Result<Array<U, Rank>> left = CreateArray<U>(space, source.extents());
  const bool same = left.ok() && left->layout().SameMapping(source.layout());
  Result<Array<U, Rank>> copy =
      same ? std::move(left)
           : CreateArray<U>(space, source.extents(), LayoutRight{});
  EXPECT_TRUE(copy.ok()) << copy.status().message();
  EXPECT_TRUE(Copy(source, *copy).ok());
  return std::move(copy).value();
}

// The elements of a rank-1 host view as a vector.
template <class View>
auto Fetch(const View& view) {
  using U = std::remove_cvref_t<decltype(*view.data())>;
  EXPECT_EQ(view.space(), MemorySpace::kHost);
  std::vector<U> out(static_cast<std::size_t>(view.size()));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = view(static_cast<index_t>(i));
  }
  return out;
}

// The elements of a rank-1 array in any space as a vector.
template <class U>
std::vector<U> FetchArray(const Array<U, 1>& array) {
  const Array<U, 1> host = Placed(array, MemorySpace::kHost);
  return Fetch(host.view());
}

// The elements of a rank-2 array in any space, column by column.
template <class U>
std::vector<U> FetchArray(const Array<U, 2>& array) {
  const Array<U, 2> host = Placed(array, MemorySpace::kHost);
  const auto view = host.view();
  std::vector<U> out;
  out.reserve(static_cast<std::size_t>(view.size()));
  for (index_t j = 0; j < view.extent(1); ++j) {
    for (index_t i = 0; i < view.extent(0); ++i) {
      out.push_back(view(i, j));
    }
  }
  return out;
}

// A host copy of a matrix in any space.
template <class Matrix>
Matrix OnHost(const Matrix& a) {
  auto copy = ToSpace(a, MemorySpace::kHost);
  EXPECT_TRUE(copy.ok()) << copy.status().message();
  return std::move(copy).value();
}

// The exact value of a computed test value, whose parts must be integers
// of magnitude below 2^24 (exact in every type); any other value is a
// failure and gives a value no test expects.
template <class T>
Exact ExactOf(T v) {
  const auto part = [](auto x) -> std::int64_t {
    const auto wide = static_cast<long double>(x);
    const bool small = wide > -0x1p24L && wide < 0x1p24L;  // not for NaN
    if (!small || std::trunc(wide) != wide) {
      ADD_FAILURE() << "computed value part " << static_cast<double>(wide)
                    << " is not an exact small integer";
      return std::int64_t{1} << 40;
    }
    return static_cast<std::int64_t>(wide);
  };
  if constexpr (kComplex<T>) {
    return {part(v.real()), part(v.imag())};
  } else {
    return {part(v), 0};
  }
}

// The host matrix of `a`: `a` itself on the host, else a copy.
template <class Matrix>
const Matrix* HostOf(const Matrix* a, Matrix& copy) {
  if (a->space() == MemorySpace::kHost) {
    return a;
  }
  copy = OnHost(*a);
  return &copy;
}

// The entries of a CSR matrix (any space), in storage order (read on the
// host, through a copy for a device matrix).
template <class T>
std::vector<Entry> EntriesOf(const CsrMatrix<T>& matrix) {
  CsrMatrix<T> copy;
  const CsrMatrix<T>& a = *HostOf(&matrix, copy);
  const std::vector<index_t> offsets = Fetch(a.row_offsets());
  const std::vector<index_t> cols = Fetch(a.col_indices());
  const std::vector<T> values = Fetch(a.values());
  std::vector<Entry> entries;
  for (index_t i = 0; i < a.rows(); ++i) {
    for (index_t k = offsets[static_cast<std::size_t>(i)];
         k < offsets[static_cast<std::size_t>(i + 1)]; ++k) {
      entries.push_back({i, cols[static_cast<std::size_t>(k)],
                         ExactOf(values[static_cast<std::size_t>(k)])});
    }
  }
  return entries;
}

// The entries of a CSC matrix (any space), in storage order.
template <class T>
std::vector<Entry> EntriesOf(const CscMatrix<T>& matrix) {
  CscMatrix<T> copy;
  const CscMatrix<T>& a = *HostOf(&matrix, copy);
  const std::vector<index_t> offsets = Fetch(a.col_offsets());
  const std::vector<index_t> rows = Fetch(a.row_indices());
  const std::vector<T> values = Fetch(a.values());
  std::vector<Entry> entries;
  for (index_t j = 0; j < a.cols(); ++j) {
    for (index_t k = offsets[static_cast<std::size_t>(j)];
         k < offsets[static_cast<std::size_t>(j + 1)]; ++k) {
      entries.push_back({rows[static_cast<std::size_t>(k)], j,
                         ExactOf(values[static_cast<std::size_t>(k)])});
    }
  }
  return entries;
}

// The entries of a COO matrix (any space), in storage order.
template <class T>
std::vector<Entry> EntriesOf(const CooMatrix<T>& matrix) {
  CooMatrix<T> copy;
  const CooMatrix<T>& a = *HostOf(&matrix, copy);
  const std::vector<index_t> rows = Fetch(a.row_indices());
  const std::vector<index_t> cols = Fetch(a.col_indices());
  const std::vector<T> values = Fetch(a.values());
  std::vector<Entry> entries;
  entries.reserve(values.size());
  for (std::size_t k = 0; k < values.size(); ++k) {
    entries.push_back({rows[k], cols[k], ExactOf(values[k])});
  }
  return entries;
}

// A host CSR matrix made from rows of (column, value) lists, checked by
// MakeCsr.
template <class T>
CsrMatrix<T> Csr(index_t m, index_t n, const std::vector<Entry>& sorted) {
  std::vector<index_t> offsets(static_cast<std::size_t>(m + 1), 0);
  std::vector<index_t> cols;
  std::vector<T> values;
  for (const Entry& e : sorted) {
    ++offsets[static_cast<std::size_t>(e.row + 1)];
    cols.push_back(e.col);
    values.push_back(ToScalar<T>(e.value));
  }
  for (index_t i = 0; i < m; ++i) {
    offsets[static_cast<std::size_t>(i + 1)] +=
        offsets[static_cast<std::size_t>(i)];
  }
  Array<index_t, 1> o = HostArray(offsets);
  Array<index_t, 1> c = HostArray(cols);
  Array<T, 1> v = HostArray(values);
  Result<CsrMatrix<T>> made = MakeCsr<T>(m, n, o, c, v);
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

// A random sparse m x n matrix as entries sorted by row then column: each
// position is stored with probability `density`, with a small nonzero
// value, or an explicit zero with probability 1/8 of the stored ones.
template <class T>
std::vector<Entry> RandomEntries(Generator& g, index_t m, index_t n,
                                 double density) {
  std::vector<Entry> entries;
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      if (g.Unit() < density) {
        const Exact v = g.Int(0, 7) == 0 ? Exact{} : SmallValue<T>(g);
        entries.push_back({i, j, v});
      }
    }
  }
  return entries;
}

}  // namespace imce::internal_sparse_test

#endif  // IMCE_FOUNDATION_SPARSE_TESTS_SPARSE_TEST_SUPPORT_H_
