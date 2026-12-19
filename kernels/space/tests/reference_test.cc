// SPDX-License-Identifier: Apache-2.0
// SolveElliptic() against the frozen references of benchmark B
// (CTX-K-SPACE-ELLIPTIC A1). The expected values are those of
// benchmarks/references/B/expected.json, written by reference_b.py by
// period-split quadrature (CTX-REF-B); none comes from IMCE. The test first
// checks that it reads the frozen files: their SHA-256 equals
// research/interfaces/ref-B.json, whose directory digest
// research/interfaces/space.json records (OVL-REFB-SPACE). For each frozen
// period eps (1/4, 1/16, 1/64) it solves -(a u')' = 1, u(0) = u(1) = 0,
// a(x) = 2 + sin(2 pi x / eps), on N = (16 / eps) 2^k cells, k = 0..3 (so
// every observation point x = j eps / 16 is a node), and compares at every
// observation point the node value with u_eps, the recovered gradient
// q_h / a with u_eps' and the recovered flux q_h with q_eps = C - x. The
// solution error must show order 2 (each observed order within 0.05 of
// 2) while standing far above the reference error allowance. The gradient
// and flux errors must be at most 1e-10 on every mesh: for a constant
// source the discrete fluxes are C_h - m_i, and C_h differs from C only by
// the quadrature error of the cell conductances (about 2e-13 at eps = 1/4,
// N = 64) and rounding, so no second-order regime of the gradient and flux
// is measurable on B (elliptic_test.cc shows their order on a manufactured
// solution).
// Also, on every mesh: both boundary values are exactly 0, the discrete
// flux constant q_0 + m_0 agrees with the frozen C to 1e-10, and the
// recovered flux falls between neighbouring observation points by their
// distance to 1e-10 (q' = -1).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/kernels/space/elliptic.h"
#include "space_test_support.h"

namespace imce {
namespace {

using space_test::Order;
using space_test::Solve;
using space_test::Solved;
using space_test::ViewOf;

// The observed solution orders must be within this of the design order 2:
// the deviation measured on these meshes is below 0.01.
constexpr double kOrderTolerance = 0.05;
// Bound of the gradient, flux, flux-constant and flux-slope errors on B:
// the quadrature error of the conductances (below 1e-12) plus the rounding
// of up to 8192 eliminations (1e-11 measured), with a margin of ten.
constexpr double kFluxBound = 1e-10;
// The solution error stays above this, and above kAllowanceFactor times the
// reference error allowance (1.4e-17), so the order is the scheme's.
constexpr double kSolutionFloor = 1e-10;
constexpr double kAllowanceFactor = 1e3;

// The largest file read (expected.json has about 0.2 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_SPACE_REPOSITORY) / relative;
}

Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

double Number(const Json& value) {
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

const Json& Element(const Json& array, std::size_t i) {
  const Result<const Json*> found = array.At(i);
  EXPECT_TRUE(found.ok()) << i;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

// The rational "p/q" (or "p") as p and q.
std::pair<std::int64_t, std::int64_t> Rational(const std::string& text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string::npos) {
    return {std::stoll(text), 1};
  }
  return {std::stoll(text.substr(0, slash)),
          std::stoll(text.substr(slash + 1))};
}

TEST(FrozenReferencesB, AreTheFilesSpaceJsonRecords) {
  const Json ref_b = ReadJson("research/interfaces/ref-B.json");
  const Json space = ReadJson("research/interfaces/space.json");
  EXPECT_EQ(Text(Member(space, "reference_sha256")),
            Text(Member(ref_b, "sha256")));
  EXPECT_EQ(Text(Member(space, "reference_path")), "benchmarks/references/B");
  EXPECT_EQ(Text(Member(ref_b, "path")), "benchmarks/references/B");
  const Json& files = Member(space, "reference_files");
  ASSERT_EQ(files.size(), 2U);
  for (const std::string_view name : {"cases.json", "expected.json"}) {
    const std::string digest =
        FileSha256(std::string("benchmarks/references/B/") += name);
    EXPECT_EQ(Text(Member(files, name)), digest) << name;
    EXPECT_EQ(Text(Member(Member(ref_b, "files"), name)), digest) << name;
  }
}

// One frozen period: eps, its observation points and reference values.
struct Period {
  std::string name;
  double eps = 0.0;
  std::int64_t cells_per_period_unit = 0;  // 16 / eps
  std::vector<double> x;
  std::vector<double> u;
  std::vector<double> du;
  std::vector<double> q;
  double flux_constant = 0.0;
  double solution_allowance = 0.0;
};

std::vector<double> Numbers(const Json& array) {
  std::vector<double> out;
  out.reserve(array.size());
  for (std::size_t i = 0; i < array.size(); ++i) {
    out.push_back(Number(Element(array, i)));
  }
  return out;
}

std::vector<Period> ReadPeriods() {
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  std::vector<Period> out;
  for (std::size_t p = 0; p < periods.size(); ++p) {
    const Json& frozen = Element(periods, p);
    Period period;
    period.name = Text(Member(frozen, "epsilon"));
    const auto [num, den] = Rational(period.name);
    EXPECT_EQ(num, 1) << period.name;
    period.eps = 1.0 / static_cast<double>(den);
    period.cells_per_period_unit = 16 * den;
    const Json& observation = Member(frozen, "observation");
    const Json& x = Member(observation, "x");
    for (std::size_t j = 0; j < x.size(); ++j) {
      const auto [xn, xd] = Rational(Text(Element(x, j)));
      // x = j eps / 16: a node of every mesh of the test, exact in binary.
      EXPECT_EQ(xn * period.cells_per_period_unit,
                static_cast<std::int64_t>(j) * xd)
          << period.name << " " << j;
      period.x.push_back(static_cast<double>(xn) / static_cast<double>(xd));
    }
    period.u = Numbers(Member(observation, "u_eps"));
    period.du = Numbers(Member(observation, "du_eps"));
    period.q = Numbers(Member(observation, "q_eps"));
    period.flux_constant = Number(Member(frozen, "flux_constant"));
    period.solution_allowance =
        Number(Member(Member(frozen, "allowance"), "solution"));
    EXPECT_EQ(period.u.size(), period.x.size());
    EXPECT_EQ(period.du.size(), period.x.size());
    EXPECT_EQ(period.q.size(), period.x.size());
    out.push_back(std::move(period));
  }
  return out;
}

struct Errors {
  double solution = 0.0;
  double gradient = 0.0;
  double flux = 0.0;
  double flux_constant = 0.0;
  double slope = 0.0;  // max |q_h(x_{j+1}) - q_h(x_j) + (x_{j+1} - x_j)|
};

Errors Measure(const Period& period, extent_t cells) {
  const double wave = 2.0 * std::numbers::pi / period.eps;
  const auto a = [wave](double& x) { return 2.0 + std::sin(wave * x); };
  const auto f = [](double&) { return 1.0; };
  Solved s = Solve(cells, a, f);
  EXPECT_TRUE(s.status.ok()) << s.status.message();
  EXPECT_EQ(s.solution.front(), 0.0);
  EXPECT_EQ(s.solution.back(), 0.0);
  Errors e;
  e.flux_constant =
      std::fabs(s.flux.front() + s.mesh.Centre(0) - period.flux_constant);
  double previous_q = 0.0;
  for (std::size_t j = 0; j < period.x.size(); ++j) {
    const double x = period.x[j];
    double u = 0.0;
    double g = 0.0;
    double q = 0.0;
    EXPECT_TRUE(RecoverSolution(s.mesh, ViewOf(s.solution), x, u).ok());
    EXPECT_TRUE(
        RecoverGradient(s.mesh, ViewOf(s.flux), a, f, {}, x, g, s.work).ok());
    EXPECT_TRUE(RecoverFlux(s.mesh, ViewOf(s.flux), f, {}, x, q, s.work).ok());
    // std::fmax would drop a NaN.
    EXPECT_TRUE(std::isfinite(u) && std::isfinite(g) && std::isfinite(q)) << x;
    e.solution = std::fmax(e.solution, std::fabs(u - period.u[j]));
    e.gradient = std::fmax(e.gradient, std::fabs(g - period.du[j]));
    e.flux = std::fmax(e.flux, std::fabs(q - period.q[j]));
    if (j > 0) {
      e.slope =
          std::fmax(e.slope, std::fabs(q - previous_q + (x - period.x[j - 1])));
    }
    previous_q = q;
  }
  return e;
}

TEST(BenchmarkB, ShowsOrderTwoInTheSolutionAndRoundingInGradientAndFlux) {
  const std::vector<Period> periods = ReadPeriods();
  ASSERT_EQ(periods.size(), 3U);
  EXPECT_EQ(periods[0].name, "1/4");
  EXPECT_EQ(periods[1].name, "1/16");
  EXPECT_EQ(periods[2].name, "1/64");
  for (const Period& period : periods) {
    ASSERT_EQ(static_cast<std::int64_t>(period.x.size()),
              period.cells_per_period_unit + 1);
    double coarse = 0.0;
    for (int k = 0; k <= 3; ++k) {
      const extent_t cells = period.cells_per_period_unit << k;
      const Errors e = Measure(period, cells);
      const std::string where = period.name + " N = " + std::to_string(cells);
      std::printf(
          "B eps=%s N=%lld solution %.6e gradient %.3e flux %.3e "
          "C %.3e slope %.3e\n",
          period.name.c_str(), static_cast<long long>(cells), e.solution,
          e.gradient, e.flux, e.flux_constant, e.slope);
      EXPECT_LE(e.gradient, kFluxBound) << where;
      EXPECT_LE(e.flux, kFluxBound) << where;
      EXPECT_LE(e.flux_constant, kFluxBound) << where;
      EXPECT_LE(e.slope, kFluxBound) << where;
      // Far above the reference error allowance, so the order is the
      // scheme's, not the reference's.
      EXPECT_GT(e.solution, kAllowanceFactor * period.solution_allowance)
          << where;
      EXPECT_GT(e.solution, kSolutionFloor) << where;
      if (k > 0) {
        const double order = Order(coarse, e.solution);
        std::printf("B eps=%s N=%lld solution order %.4f\n",
                    period.name.c_str(), static_cast<long long>(cells), order);
        EXPECT_NEAR(order, 2.0, kOrderTolerance) << where;
      }
      coarse = e.solution;
    }
  }
}

}  // namespace
}  // namespace imce
