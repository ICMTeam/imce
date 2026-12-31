// SPDX-License-Identifier: Apache-2.0
// imce.kernels.algebra.decomposition.schwarz_iterations: iteration counts of
// the Krylov solves preconditioned by the Schwarz methods on the 2D and 3D
// Poisson problems, over three subdomain counts and three mesh sizes (the
// claim's tables). Every solve starts from x = 0 with a pseudo-random b and
// the relative tolerance 1e-8, and its returned x is checked by the test's
// own residual. The bounds are recorded measurements (set above the values
// measured when the test was written), not an independent reference; the
// ratios compare counts of the same test.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <numbers>
#include <string>
#include <tuple>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::decomposition_test {
namespace {

// The relative tolerance of every solve.
constexpr double kTolerance = 1e-8;
// The subdomains per direction of the 2D tables: p x p = 16, 64 and 256
// subdomains; the comparisons use the first and the last.
constexpr std::array<index_t, 3> kSides = {4, 8, 16};
constexpr index_t kFew = kSides.front();
constexpr index_t kMany = kSides.back();
// The unit roundoff of double.
constexpr long double kU = 0x1p-53L;

// The Schwarz variants of the claim's table.
enum class Variant : std::uint8_t {
  kAsNone,    // additive, one level, PCG
  kAsAdd,     // additive, additive coarse, PCG
  kAsBal,     // additive, balanced coarse, PCG
  kRasNone,   // restricted, one level, GMRES
  kRasBal,    // restricted, balanced coarse, GMRES
  kOrasNone,  // optimised restricted, one level, GMRES
  kOrasBal,   // optimised restricted, balanced coarse, GMRES
};

constexpr std::array<Variant, 7> kVariants = {
    Variant::kAsNone, Variant::kAsAdd,    Variant::kAsBal,  Variant::kRasNone,
    Variant::kRasBal, Variant::kOrasNone, Variant::kOrasBal};

const char* Name(Variant v) {
  constexpr std::array<const char*, 7> kNames = {
      "AS",           "AS+additive", "AS+balanced",  "RAS",
      "RAS+balanced", "ORAS",        "ORAS+balanced"};
  return kNames[static_cast<std::size_t>(v)];
}

// The Robin weight of the claim: theta = (pi h / H)^(2/3).
double Theta(index_t h_ratio) {
  return std::pow(std::numbers::pi / static_cast<double>(h_ratio), 2.0 / 3.0);
}

SchwarzOptions OptionsOf(Variant v, index_t h_ratio) {
  SchwarzOptions o;
  switch (v) {
    case Variant::kAsNone:
      break;
    case Variant::kAsAdd:
      o.coarse = SchwarzCoarse::kAdditive;
      break;
    case Variant::kAsBal:
      o.coarse = SchwarzCoarse::kBalanced;
      break;
    case Variant::kRasNone:
      o.method = SchwarzMethod::kRestricted;
      break;
    case Variant::kRasBal:
      o.method = SchwarzMethod::kRestricted;
      o.coarse = SchwarzCoarse::kBalanced;
      break;
    case Variant::kOrasNone:
      o.method = SchwarzMethod::kOptimizedRestricted;
      o.robin_weight = Theta(h_ratio);
      break;
    case Variant::kOrasBal:
      o.method = SchwarzMethod::kOptimizedRestricted;
      o.coarse = SchwarzCoarse::kBalanced;
      o.robin_weight = Theta(h_ratio);
      break;
  }
  return o;
}

// The true residual of x (long double) is at most the threshold plus the
// rounding of its evaluation in double, 7 u || |b| + |A| |x| ||_2.
void ExpectSolved(const Entries& a, const std::vector<double>& b,
                  const std::vector<double>& x, double threshold,
                  const std::string& what) {
  for (const double v : x) {
    ASSERT_TRUE(std::isfinite(v)) << what;
  }
  std::vector<long double> size(b.size());
  for (std::size_t i = 0; i < b.size(); ++i) {
    size[i] = std::fabs(static_cast<long double>(b[i]));
  }
  for (const auto& [rc, v] : a) {
    size[static_cast<std::size_t>(rc.first)] += std::fabs(
        static_cast<long double>(v) * x[static_cast<std::size_t>(rc.second)]);
  }
  long double s = 0.0L;
  for (const long double e : size) {
    s += e * e;
  }
  const long double bound = threshold + (7.0L * kU * std::sqrt(s));
  EXPECT_LE(Residual(a, b, x), bound) << what;
}

// Iterations of the Krylov solve of the 2D or 3D Poisson problem on
// (H/h) p - 1 points per direction, p^d boxes, with variant `v`.
int SchwarzIterations(std::size_t dim, index_t h_ratio, index_t p,
                      index_t overlap, Variant v) {
  const index_t nn = (h_ratio * p) - 1;
  const std::vector<index_t> points(dim, nn);
  const Entries e = GridLaplacian(points);
  index_t n = 1;
  index_t boxes = 1;
  for (std::size_t k = 0; k < dim; ++k) {
    n *= nn;
    boxes *= p;
  }
  const CsrMatrix<double> a = Csr(n, e);
  const Result<std::vector<index_t>> owner =
      GridPartition(points, std::vector<index_t>(dim, p));
  EXPECT_TRUE(owner.ok());
  const Result<SubdomainPartition> part =
      MakeSubdomainPartition(a, *owner, boxes, overlap);
  EXPECT_TRUE(part.ok()) << part.status().message();
  const Result<SchwarzPreconditioner> m =
      MakeSchwarz(a, *part, OptionsOf(v, h_ratio));
  EXPECT_TRUE(m.ok()) << m.status().message();
  const Result<SparseOperator<double>> op = MakeSparseOperator<double>(a);
  EXPECT_TRUE(op.ok());
  const std::vector<double> bv = RandomVector(static_cast<std::size_t>(n), 7);
  Array<double, 1> b = HostVector(bv);
  Array<double, 1> x = HostVector(std::vector<double>(bv.size(), 0.0));
  KrylovOptions<double> k;
  const bool symmetric =
      v == Variant::kAsNone || v == Variant::kAsAdd || v == Variant::kAsBal;
  if (symmetric) {
    k.method = KrylovMethod::kPcg;
    k.left = &*m;
  } else {
    k.method = KrylovMethod::kGmres;
    k.right = &*m;
  }
  k.relative_tolerance = kTolerance;
  k.restart = 300;
  k.max_iterations = 600;
  KrylovReport r;
  const Status s = SolveKrylov<double>(*op, b.view(), x.view(), k, r);
  const std::string what = std::string(Name(v)) + " d=" + std::to_string(dim) +
                           " H/h=" + std::to_string(h_ratio) +
                           " p=" + std::to_string(p) +
                           " overlap=" + std::to_string(overlap);
  EXPECT_TRUE(s.ok()) << what << ": " << s.message();
  EXPECT_EQ(r.outcome, KrylovOutcome::kConverged) << what;
  ExpectSolved(e, bv, Values(x), kTolerance * static_cast<double>(Norm(bv)),
               what);
  return static_cast<int>(r.iterations);
}

using Key = std::tuple<Variant, index_t, index_t, index_t>;  // v, H/h, δ, p

// The bounds of the claim for the balanced variants (overlap 1 and 2) and
// AS+additive (overlap 1), by H/h = 4, 8, 16 (every p).
int Bound(Variant v, index_t h_ratio) {
  std::size_t i = 2;  // H/h = 16
  if (h_ratio == 4) {
    i = 0;
  } else if (h_ratio == 8) {
    i = 1;
  }
  switch (v) {
    case Variant::kAsBal:
      return std::array<int, 3>{28, 40, 56}[i];
    case Variant::kRasBal:
      return std::array<int, 3>{22, 30, 42}[i];
    case Variant::kOrasBal:
      return std::array<int, 3>{22, 32, 44}[i];
    case Variant::kAsAdd:
      return std::array<int, 3>{45, 65, 85}[i];
    default:
      return 0;
  }
}

// The variants of the table by overlap: all seven with overlap 1, the
// balanced ones with overlap 2.
std::vector<Variant> VariantsOf(index_t overlap) {
  if (overlap == 1) {
    return {kVariants.begin(), kVariants.end()};
  }
  return {Variant::kAsBal, Variant::kRasBal, Variant::kOrasBal};
}

TEST(SchwarzIterations, Poisson2DThreeSubdomainCountsThreeMeshSizes) {
  std::map<Key, int> c;
  for (const index_t hh : {4, 8, 16}) {
    for (const index_t overlap : {1, 2}) {
      for (const Variant v : VariantsOf(overlap)) {
        std::printf(
            "2D H/h=%2lld overlap=%lld %-14s:", static_cast<long long>(hh),
            static_cast<long long>(overlap), Name(v));
        for (const index_t p : kSides) {
          const int it = SchwarzIterations(2, hh, p, overlap, v);
          c[Key(v, hh, overlap, p)] = it;
          std::printf(" p=%-2lld %3d", static_cast<long long>(p), it);
          std::fflush(stdout);
          // Bounded with the coarse space, for every subdomain count.
          if (v == Variant::kAsBal || v == Variant::kRasBal ||
              v == Variant::kOrasBal || v == Variant::kAsAdd) {
            EXPECT_LE(it, Bound(v, hh)) << Name(v) << " H/h=" << hh
                                        << " overlap=" << overlap << " p=" << p;
          }
        }
        std::printf("\n");
      }
    }
  }
  constexpr index_t kOne = 1;
  for (const index_t hh : {4, 8, 16}) {
    const std::string at = " H/h=" + std::to_string(hh) + " overlap=1";
    // Without the coarse space the count grows: at least doubles from
    // 4 x 4 to 16 x 16 subdomains, and at 16 x 16 is at least 1.5 times
    // the balanced count of the same method.
    const std::array<std::array<Variant, 2>, 3> pairs = {
        {{Variant::kAsNone, Variant::kAsBal},
         {Variant::kRasNone, Variant::kRasBal},
         {Variant::kOrasNone, Variant::kOrasBal}}};
    for (const auto& [one, two] : pairs) {
      EXPECT_GE(c.at(Key(one, hh, kOne, kMany)),
                2 * c.at(Key(one, hh, kOne, kFew)))
          << Name(one) << at;
      EXPECT_GE(2 * c.at(Key(one, hh, kOne, kMany)),
                3 * c.at(Key(two, hh, kOne, kMany)))
          << Name(one) << at;
    }
    // The additive coarse correction helps less: at 16 x 16 at most
    // 0.85 times the one-level count.
    EXPECT_LE(100 * c.at(Key(Variant::kAsAdd, hh, kOne, kMany)),
              85 * c.at(Key(Variant::kAsNone, hh, kOne, kMany)))
        << at;
    // The Robin condition pays: for H/h = 8 and 16, one-level ORAS needs
    // at most 0.9 times the RAS count at 16 x 16.
    if (hh >= 8) {
      EXPECT_LE(10 * c.at(Key(Variant::kOrasNone, hh, kOne, kMany)),
                9 * c.at(Key(Variant::kRasNone, hh, kOne, kMany)))
          << at;
    }
  }
}

TEST(SchwarzIterations, Poisson3DThreeSubdomainCounts) {
  for (const index_t overlap : {1, 2}) {
    std::printf("3D H/h=4 overlap=%lld AS+balanced:",
                static_cast<long long>(overlap));
    for (const index_t p : {2, 3, 4}) {
      const int it = SchwarzIterations(3, 4, p, overlap, Variant::kAsBal);
      std::printf(" p=%lld %d", static_cast<long long>(p), it);
      EXPECT_LE(it, 28) << "3D overlap=" << overlap << " p=" << p;
    }
    std::printf("\n");
  }
}

}  // namespace
}  // namespace imce::decomposition_test
