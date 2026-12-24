// SPDX-License-Identifier: Apache-2.0
// Tests of the stated bound of sparse_blas.h (CTX-F-SPARSE, A2): on
// pseudo-random data that do round (values in [-1, 1], complex parts
// independent), SparseMv, SparseMm and SparseTriangularSolve satisfy the
// bound stated in sparse_blas.h in every space of the build, and in the
// CUDA build the device results agree with the host results within twice
// the bound (products) or within the forward error the residual bounds
// allow (triangular solve). The exact results, the moduli and the
// residuals are evaluated in long double (64-bit significand) from the
// rounded inputs, independently of the code under test. A CUDA build
// requires the device; any other build checks that the device is refused.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_sparse_test {
namespace {

template <class T>
class DeviceParityTest : public ::testing::Test {};
TYPED_TEST_SUITE(DeviceParityTest, ScalarTypes);

// A complex number in long double: the reference arithmetic.
struct Wide {
  long double re = 0;
  long double im = 0;
  friend Wide operator+(Wide a, Wide b) { return {a.re + b.re, a.im + b.im}; }
  friend Wide operator-(Wide a, Wide b) { return {a.re - b.re, a.im - b.im}; }
  friend Wide operator*(Wide a, Wide b) {
    return {(a.re * b.re) - (a.im * b.im), (a.re * b.im) + (a.im * b.re)};
  }
  friend Wide operator/(Wide a, Wide b) {
    const long double d = (b.re * b.re) + (b.im * b.im);
    return {((a.re * b.re) + (a.im * b.im)) / d,
            ((a.im * b.re) - (a.re * b.im)) / d};
  }
};

long double Abs(Wide a) { return std::hypot(a.re, a.im); }

template <class T>
Wide WideOf(T v) {
  if constexpr (kComplex<T>) {
    return {static_cast<long double>(v.real()),
            static_cast<long double>(v.imag())};
  } else {
    return {static_cast<long double>(v), 0};
  }
}

template <class T>
using Real = std::conditional_t<std::is_same_v<T, float> ||
                                    std::is_same_v<T, Complex<float>>,
                                float, double>;

// The unit roundoff u of the real type of T and gamma_k = k u / (1 - k u).
template <class T>
long double Gamma(index_t k) {
  const long double u =
      static_cast<long double>(std::numeric_limits<Real<T>>::epsilon()) / 2;
  const long double ku = static_cast<long double>(k) * u;
  EXPECT_LT(ku, 0.5L);
  return ku / (1 - ku);
}

// A value in [-1, 1] (both parts for a complex type), rounded to T.
template <class T>
T RandomValue(Generator& g) {
  using R = Real<T>;
  const auto part = [&] { return static_cast<R>((2 * g.Unit()) - 1); };
  if constexpr (kComplex<T>) {
    const R re = part();
    return T(re, part());
  } else {
    return part();
  }
}

// A sparse matrix with T values: entries sorted by row then column.
template <class T>
struct Sparse {
  index_t rows = 0;
  index_t cols = 0;
  std::vector<index_t> offsets;
  std::vector<index_t> indices;
  std::vector<T> values;

  [[nodiscard]] CsrMatrix<T> Make() const {
    Array<index_t, 1> o = HostArray(offsets);
    Array<index_t, 1> c = HostArray(indices);
    Array<T, 1> v = HostArray(values);
    Result<CsrMatrix<T>> made = MakeCsr<T>(rows, cols, o, c, v);
    EXPECT_TRUE(made.ok()) << made.status().message();
    return std::move(made).value();
  }
};

template <class T>
Sparse<T> RandomSparse(Generator& g, index_t m, index_t n, double density) {
  Sparse<T> s{m, n, {0}, {}, {}};
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      if (g.Unit() < density) {
        s.indices.push_back(j);
        s.values.push_back(RandomValue<T>(g));
      }
    }
    s.offsets.push_back(static_cast<index_t>(s.indices.size()));
  }
  return s;
}

template <class T>
std::vector<T> RandomValues(Generator& g, index_t n) {
  std::vector<T> v;
  v.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    v.push_back(RandomValue<T>(g));
  }
  return v;
}

// The worst ratio of an error to its bound seen by a test, printed so the
// recorded output shows how close the results come to the bound.
struct Worst {
  long double ratio = 0;
  void See(long double error, long double bound) {
    if (bound > 0) {
      ratio = std::max(ratio, error / bound);
    } else if (error > 0) {
      ratio = std::numeric_limits<long double>::infinity();
    }
  }
};

// Runs y <- alpha A x + beta y in `space` and returns y on the host.
template <class T>
std::vector<T> RunMv(MemorySpace space, T alpha, const Sparse<T>& a,
                     const std::vector<T>& x, T beta,
                     const std::vector<T>& y0) {
  Result<CsrMatrix<T>> matrix = ToSpace(a.Make(), space);
  EXPECT_TRUE(matrix.ok());
  Array<T, 1> xd = Placed(HostArray(x), space);
  Array<T, 1> yd = Placed(HostArray(y0), space);
  EXPECT_TRUE(SparseMv(alpha, *matrix, xd.view(), beta, yd.view()).ok());
  EXPECT_TRUE(Fence(space).ok());
  return FetchArray(yd);
}

// The bound of sparse_blas.h for row r of a product and the exact result.
template <class T>
void MvBound(T alpha, const Sparse<T>& a, const std::vector<T>& x, T beta,
             const std::vector<T>& y0, index_t r, Wide* exact,
             long double* bound) {
  Wide s;
  long double magnitude = 0;
  const auto begin = a.offsets[static_cast<std::size_t>(r)];
  const auto end = a.offsets[static_cast<std::size_t>(r + 1)];
  for (index_t k = begin; k < end; ++k) {
    const Wide av = WideOf(a.values[static_cast<std::size_t>(k)]);
    const Wide xv = WideOf(
        x[static_cast<std::size_t>(a.indices[static_cast<std::size_t>(k)])]);
    s = s + (av * xv);
    magnitude += Abs(av) * Abs(xv);
  }
  const Wide yv = WideOf(y0[static_cast<std::size_t>(r)]);
  *exact = (WideOf(alpha) * s) + (WideOf(beta) * yv);
  *bound = Gamma<T>(end - begin + 6) *
           ((Abs(WideOf(alpha)) * magnitude) + (Abs(WideOf(beta)) * Abs(yv)));
}

template <class T>
std::vector<std::pair<T, T>> ParityScalars() {
  using R = Real<T>;
  if constexpr (kComplex<T>) {
    return {{T(R{1}), T(R{0})},
            {T(R{0.7}, R{-0.3}), T(R{-1.3}, R{0.4})},
            {T(R{-2.5}), T(R{1})}};
  } else {
    return {{T(1), T(0)}, {T(0.7), T(-1.3)}, {T(-2.5), T(1)}};
  }
}

TYPED_TEST(DeviceParityTest, DeviceIsPresentExactlyInTheCudaBuild) {
  Result<Buffer<double>> buffer = CreateBuffer<double>(MemorySpace::kDevice, 1);
  if (kDeviceBuild) {
    EXPECT_TRUE(buffer.ok()) << buffer.status().message();
    EXPECT_EQ(Spaces().size(), 2U);
  } else {
    EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
    EXPECT_EQ(Spaces().size(), 1U);
  }
}

TYPED_TEST(DeviceParityTest, MvWithinTheStatedBound) {
  using T = TypeParam;
  Generator g(31);
  Worst worst;
  Worst agreement;
  for (const auto& [m, n, density] :
       std::vector<std::tuple<index_t, index_t, double>>{
           {300, 200, 0.05}, {64, 64, 0.5}, {17, 900, 0.2}, {1, 1, 1.0}}) {
    const Sparse<T> a = RandomSparse<T>(g, m, n, density);
    for (const auto& [alpha, beta] : ParityScalars<T>()) {
      const std::vector<T> x = RandomValues<T>(g, n);
      const std::vector<T> y0 = RandomValues<T>(g, m);
      const std::vector<T> host =
          RunMv(MemorySpace::kHost, alpha, a, x, beta, y0);
      std::vector<T> device;
      if (kDeviceBuild) {
        device = RunMv(MemorySpace::kDevice, alpha, a, x, beta, y0);
      }
      for (index_t r = 0; r < m; ++r) {
        Wide exact;
        long double bound = 0;
        MvBound(alpha, a, x, beta, y0, r, &exact, &bound);
        const long double host_error =
            Abs(WideOf(host[static_cast<std::size_t>(r)]) - exact);
        EXPECT_LE(host_error, bound) << "host row " << r;
        worst.See(host_error, bound);
        if (kDeviceBuild) {
          const T d = device[static_cast<std::size_t>(r)];
          const long double device_error = Abs(WideOf(d) - exact);
          EXPECT_LE(device_error, bound) << "device row " << r;
          worst.See(device_error, bound);
          const long double difference =
              Abs(WideOf(d) - WideOf(host[static_cast<std::size_t>(r)]));
          EXPECT_LE(difference, 2 * bound) << "device - host row " << r;
          agreement.See(difference, 2 * bound);
        }
      }
    }
  }
  // An empty row: y_r = beta y_r on entry, within the bound stated with
  // the output on entry (beta = 3/64, y = 1 + epsilon rounds).
  {
    using R = Real<T>;
    const Sparse<T> empty{1, 1, {0, 0}, {}, {}};
    const T y_entry = T(R{1} + std::numeric_limits<R>::epsilon());
    const T beta = T(R{3} / R{64});
    const std::vector<T> x{T(R{1})};
    Wide exact;
    long double bound = 0;
    MvBound(T(R{1}), empty, x, beta, {y_entry}, 0, &exact, &bound);
    EXPECT_GT(bound, 0.0L);
    std::vector<std::vector<T>> results;
    for (const MemorySpace space : Spaces()) {
      results.push_back(RunMv(space, T(R{1}), empty, x, beta, {y_entry}));
      const long double error = Abs(WideOf(results.back()[0]) - exact);
      EXPECT_LE(error, bound) << "empty row, " << SpaceName(space);
      worst.See(error, bound);
    }
    if (results.size() == 2) {
      const long double difference =
          Abs(WideOf(results[1][0]) - WideOf(results[0][0]));
      EXPECT_LE(difference, 2 * bound) << "empty row, device - host";
      agreement.See(difference, 2 * bound);
    }
  }
  std::cout << "SparseMv: worst error / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |device - host| / (2 bound) "
            << static_cast<double>(agreement.ratio)
            << (kDeviceBuild ? "" : " (host-only build)") << "\n";
}

TYPED_TEST(DeviceParityTest, MmWithinTheStatedBound) {
  using T = TypeParam;
  Generator g(32);
  Worst worst;
  Worst agreement;
  const index_t m = 120;
  const index_t n = 90;
  const index_t p = 7;
  const Sparse<T> a = RandomSparse<T>(g, m, n, 0.1);
  for (const auto& [alpha, beta] : ParityScalars<T>()) {
    // Column j of B and C as vectors; C in the left layout.
    std::vector<std::vector<T>> b(static_cast<std::size_t>(p));
    std::vector<std::vector<T>> c0(static_cast<std::size_t>(p));
    for (index_t j = 0; j < p; ++j) {
      b[static_cast<std::size_t>(j)] = RandomValues<T>(g, n);
      c0[static_cast<std::size_t>(j)] = RandomValues<T>(g, m);
    }
    std::vector<std::vector<T>> results;
    for (const MemorySpace space : Spaces()) {
      Result<Array<T, 2>> bh =
          CreateArray<T>(MemorySpace::kHost, *MakeExtents(n, p));
      Result<Array<T, 2>> ch =
          CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, p));
      ASSERT_TRUE(bh.ok() && ch.ok());
      for (index_t j = 0; j < p; ++j) {
        for (index_t i = 0; i < n; ++i) {
          bh->view()(i, j) =
              b[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)];
        }
        for (index_t i = 0; i < m; ++i) {
          ch->view()(i, j) =
              c0[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)];
        }
      }
      Result<CsrMatrix<T>> matrix = ToSpace(a.Make(), space);
      ASSERT_TRUE(matrix.ok());
      Array<T, 2> bd = Placed(*bh, space);
      Array<T, 2> cd = Placed(*ch, space);
      ASSERT_TRUE(SparseMm(alpha, *matrix, bd.view(), beta, cd.view()).ok());
      ASSERT_TRUE(Fence(space).ok());
      const Array<T, 2> c = Placed(cd, MemorySpace::kHost);
      std::vector<T> flat;
      for (index_t j = 0; j < p; ++j) {
        for (index_t i = 0; i < m; ++i) {
          flat.push_back(c.view()(i, j));
        }
      }
      results.push_back(flat);
    }
    for (index_t j = 0; j < p; ++j) {
      for (index_t r = 0; r < m; ++r) {
        Wide exact;
        long double bound = 0;
        MvBound(alpha, a, b[static_cast<std::size_t>(j)], beta,
                c0[static_cast<std::size_t>(j)], r, &exact, &bound);
        const auto at = static_cast<std::size_t>((j * m) + r);
        for (const std::vector<T>& result : results) {
          const long double error = Abs(WideOf(result[at]) - exact);
          EXPECT_LE(error, bound) << "row " << r << " column " << j;
          worst.See(error, bound);
        }
        if (results.size() == 2) {
          const long double difference =
              Abs(WideOf(results[1][at]) - WideOf(results[0][at]));
          EXPECT_LE(difference, 2 * bound) << "device - host";
          agreement.See(difference, 2 * bound);
        }
      }
    }
  }
  std::cout << "SparseMm: worst error / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |device - host| / (2 bound) "
            << static_cast<double>(agreement.ratio)
            << (kDeviceBuild ? "" : " (host-only build)") << "\n";
}

// A random n x n triangle, diagonally dominant, so its solution is well
// conditioned: |t_rr| = 1 + sum of the moduli of the row's strict entries,
// with a random sign or phase; for a unit diagonal (`unit`), whose stored
// diagonal is not read, the strict entries of each row are scaled to moduli
// summing to 0.49 before rounding (at most 1/2 after it). Entries of the other
// triangle are stored too (with random values the solve must ignore).
template <class T>
Sparse<T> RandomTriangle(Generator& g, index_t n, bool lower, bool unit) {
  using R = Real<T>;
  Sparse<T> s{n, n, {0}, {}, {}};
  for (index_t i = 0; i < n; ++i) {
    long double row_sum = 0;
    std::vector<std::pair<index_t, T>> row;
    for (index_t j = 0; j < n; ++j) {
      const bool inside = lower ? j < i : j > i;
      if (j != i && g.Unit() < (inside ? 0.08 : 0.03)) {
        const T v = RandomValue<T>(g);
        row.emplace_back(j, v);
        if (inside) {
          row_sum += Abs(WideOf(v));
        }
      }
    }
    if (unit && row_sum > 0.49L) {
      const R scale = static_cast<R>(0.49L / row_sum);
      for (auto& [j, v] : row) {
        if (lower ? j < i : j > i) {
          v = v * scale;
        }
      }
    }
    const R magnitude = static_cast<R>(1 + row_sum);
    T d;
    if constexpr (kComplex<T>) {
      const double angle = 6.283185307179586 * g.Unit();
      d = T(static_cast<R>(magnitude * std::cos(angle)),
            static_cast<R>(magnitude * std::sin(angle)));
    } else {
      d = g.Unit() < 0.5 ? -magnitude : magnitude;
    }
    row.emplace_back(i, d);
    std::sort(row.begin(), row.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [j, v] : row) {
      s.indices.push_back(j);
      s.values.push_back(v);
    }
    s.offsets.push_back(static_cast<index_t>(s.indices.size()));
  }
  return s;
}

// Solves the triangle in `space` and returns x on the host.
template <class T>
std::vector<T> RunSolve(MemorySpace space, bool lower, bool unit, T alpha,
                        const Sparse<T>& t, const std::vector<T>& b) {
  Result<CsrMatrix<T>> matrix = ToSpace(t.Make(), space);
  EXPECT_TRUE(matrix.ok());
  Array<T, 1> bd = Placed(HostArray(b), space);
  Array<T, 1> xd = Placed(HostArray(std::vector<T>(b.size(), T{})), space);
  EXPECT_TRUE(SparseTriangularSolve(
                  lower ? SparseTriangle::kLower : SparseTriangle::kUpper,
                  unit ? SparseDiagonal::kUnit : SparseDiagonal::kNonUnit,
                  alpha, *matrix, bd.view(), xd.view())
                  .ok());
  return FetchArray(xd);
}

// The dense triangle T (with ones on the diagonal when `unit`) in long
// double, element (i, j) at i * n + j.
template <class T>
std::vector<Wide> DenseTriangle(const Sparse<T>& t, bool lower, bool unit) {
  const index_t n = t.rows;
  std::vector<Wide> dense(static_cast<std::size_t>(n * n));
  for (index_t i = 0; i < n; ++i) {
    for (index_t k = t.offsets[static_cast<std::size_t>(i)];
         k < t.offsets[static_cast<std::size_t>(i + 1)]; ++k) {
      const index_t j = t.indices[static_cast<std::size_t>(k)];
      const bool inside = lower ? j < i : j > i;
      if (inside || (j == i && !unit)) {
        dense[static_cast<std::size_t>((i * n) + j)] =
            WideOf(t.values[static_cast<std::size_t>(k)]);
      }
    }
    if (unit) {
      dense[static_cast<std::size_t>((i * n) + i)] = {1, 0};
    }
  }
  return dense;
}

// |T^{-1}| in long double, by substitution for each column of the
// identity.
std::vector<long double> AbsInverse(const std::vector<Wide>& dense, index_t n,
                                    bool lower) {
  std::vector<long double> out(static_cast<std::size_t>(n * n));
  std::vector<Wide> x(static_cast<std::size_t>(n));
  for (index_t c = 0; c < n; ++c) {
    for (index_t step = 0; step < n; ++step) {
      const index_t i = lower ? step : n - 1 - step;
      Wide s = i == c ? Wide{1, 0} : Wide{};
      for (index_t j = 0; j < n; ++j) {
        if (lower ? j < i : j > i) {
          s = s - (dense[static_cast<std::size_t>((i * n) + j)] *
                   x[static_cast<std::size_t>(j)]);
        }
      }
      x[static_cast<std::size_t>(i)] =
          s / dense[static_cast<std::size_t>((i * n) + i)];
    }
    for (index_t i = 0; i < n; ++i) {
      out[static_cast<std::size_t>((i * n) + c)] =
          Abs(x[static_cast<std::size_t>(i)]);
    }
  }
  return out;
}

TYPED_TEST(DeviceParityTest, TriangularSolveWithinTheStatedBound) {
  using T = TypeParam;
  using R = Real<T>;
  Generator g(33);
  Worst worst;
  Worst agreement;
  const index_t n = 150;
  T alpha{};
  if constexpr (kComplex<T>) {
    alpha = T(R{0.6}, R{-0.45});
  } else {
    alpha = T(R{-0.75});
  }
  for (const bool lower : {true, false}) {
    for (const bool unit : {false, true}) {
      const Sparse<T> t = RandomTriangle<T>(g, n, lower, unit);
      // Diagonal dominance, checked on the stored matrix: the moduli of
      // the strict entries of each row sum to less than the modulus of the
      // diagonal that is used (1 for a unit diagonal).
      for (index_t i = 0; i < n; ++i) {
        long double strict = 0;
        long double diagonal = unit ? 1 : 0;
        for (index_t k = t.offsets[static_cast<std::size_t>(i)];
             k < t.offsets[static_cast<std::size_t>(i) + 1]; ++k) {
          const index_t j = t.indices[static_cast<std::size_t>(k)];
          const long double modulus =
              Abs(WideOf(t.values[static_cast<std::size_t>(k)]));
          if (lower ? j < i : j > i) {
            strict += modulus;
          } else if (j == i && !unit) {
            diagonal = modulus;
          }
        }
        ASSERT_LT(strict, diagonal) << "row " << i;
        if (unit) {
          ASSERT_LE(strict, 0.5L) << "row " << i;
        }
      }
      const std::vector<T> b = RandomValues<T>(g, n);
      const std::vector<Wide> dense = DenseTriangle(t, lower, unit);
      std::vector<std::vector<T>> results;
      for (const MemorySpace space : Spaces()) {
        results.push_back(RunSolve(space, lower, unit, alpha, t, b));
      }
      // The residual bound of each result, row by row.
      std::vector<std::vector<long double>> residual_bounds;
      for (const std::vector<T>& x : results) {
        std::vector<long double> bounds;
        for (index_t i = 0; i < n; ++i) {
          Wide r = WideOf(alpha) * WideOf(b[static_cast<std::size_t>(i)]);
          long double magnitude =
              Abs(WideOf(alpha)) * Abs(WideOf(b[static_cast<std::size_t>(i)]));
          index_t used = 0;
          for (index_t j = 0; j < n; ++j) {
            const Wide tij = dense[static_cast<std::size_t>((i * n) + j)];
            if (tij.re != 0 || tij.im != 0) {
              r = r - (tij * WideOf(x[static_cast<std::size_t>(j)]));
              magnitude +=
                  Abs(tij) * Abs(WideOf(x[static_cast<std::size_t>(j)]));
              used += (j != i || !unit) ? 1 : 0;
            }
          }
          const long double bound = Gamma<T>(used + 10) * magnitude;
          EXPECT_LE(Abs(r), bound)
              << (lower ? "L" : "U") << (unit ? " unit" : "") << " row " << i;
          worst.See(Abs(r), bound);
          bounds.push_back(bound);
        }
        residual_bounds.push_back(bounds);
      }
      if (results.size() == 2) {
        // x_device - x_host = T^{-1} (r_host - r_device), so its modulus
        // is at most |T^{-1}| (rho_host + rho_device).
        const std::vector<long double> inverse = AbsInverse(dense, n, lower);
        for (index_t i = 0; i < n; ++i) {
          long double allowed = 0;
          for (index_t j = 0; j < n; ++j) {
            allowed += inverse[static_cast<std::size_t>((i * n) + j)] *
                       (residual_bounds[0][static_cast<std::size_t>(j)] +
                        residual_bounds[1][static_cast<std::size_t>(j)]);
          }
          const long double difference =
              Abs(WideOf(results[1][static_cast<std::size_t>(i)]) -
                  WideOf(results[0][static_cast<std::size_t>(i)]));
          EXPECT_LE(difference, allowed) << "device - host row " << i;
          agreement.See(difference, allowed);
        }
      }
    }
  }
  std::cout << "SparseTriangularSolve: worst residual / bound "
            << static_cast<double>(worst.ratio)
            << ", worst |device - host| / allowed "
            << static_cast<double>(agreement.ratio)
            << (kDeviceBuild ? "" : " (host-only build)") << "\n";
}

}  // namespace
}  // namespace imce::internal_sparse_test
