// SPDX-License-Identifier: Apache-2.0
// EffectiveCoefficient() against the frozen references of benchmark B
// (CTX-K-MULTISCALE A1). The expected values are those of
// benchmarks/references/B/expected.json, written by reference_b.py by
// period-split Gauss-Legendre quadrature (CTX-REF-B); none comes from IMCE.
// The test first checks that it reads the frozen file: its SHA-256 and the
// list of periods equal research/interfaces/ref-B.json. For each frozen
// period eps (1/4, 1/16, 1/64) the frozen mean inverse coefficient
// int_0^1 1 / a over [0, 1], a(x) = 2 + sin(2 pi x / eps), is within 4e-16
// of 1 / sqrt 3 (CLM-REFB-FLUX); its reciprocal is the harmonic mean the
// coarse effective model of benchmark B uses. The effective coefficient
// over [0, 1] (1 / eps periods, 64 nodes per period) and over a single
// period [0, eps] (64 nodes) must equal that reciprocal, and sqrt 3, to
// 1e-13 relative, each call charging one evaluation per node.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/effective.h"
#include "imce/kernels/multiscale/work.h"

namespace imce {
namespace {

// The sums over [0, 1] have up to 4096 terms below 1; their rounding, with
// that of the sine arguments (below 2 pi 64), stays far below 1e-13
// relative. The trapezoidal truncation at 64 nodes per period is below
// 1e-35 (effective.h); the frozen mean is within 4e-16 of 1 / sqrt 3.
constexpr double kTolerance = 1e-13;
// The frozen mean inverse coefficient agrees with 1 / sqrt 3 to this
// (checked by reference_b.py, CLM-REFB-FLUX).
constexpr double kFrozenTolerance = 4e-16;
constexpr extent_t kNodesPerPeriod = 64;

// The largest file read (expected.json has about 0.2 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_MULTISCALE_REPOSITORY) / relative;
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

const Json& Element(const Json& array, std::size_t i) {
  const Result<const Json*> found = array.At(i);
  EXPECT_TRUE(found.ok()) << i;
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

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return hex.ok() ? *hex : std::string();
}

// The denominator q of the frozen period name "1/q".
std::int64_t Denominator(const std::string& name) {
  EXPECT_EQ(name.substr(0, 2), "1/") << name;
  return std::stoll(name.substr(2));
}

void ExpectRelative(double actual, double expected, double tolerance) {
  EXPECT_LE(std::fabs(actual - expected), tolerance * std::fabs(expected))
      << "actual " << actual << " expected " << expected;
}

TEST(FrozenReferencesB, AreTheFilesRefBRecords) {
  const Json ref_b = ReadJson("research/interfaces/ref-B.json");
  EXPECT_EQ(Text(Member(ref_b, "path")), "benchmarks/references/B");
  EXPECT_EQ(Text(Member(Member(ref_b, "files"), "expected.json")),
            FileSha256("benchmarks/references/B/expected.json"));
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  const Json& names = Member(ref_b, "periods");
  ASSERT_EQ(periods.size(), 3U);
  ASSERT_EQ(names.size(), periods.size());
  for (std::size_t p = 0; p < periods.size(); ++p) {
    EXPECT_EQ(Text(Member(Element(periods, p), "epsilon")),
              Text(Element(names, p)));
  }
}

TEST(FrozenReferencesB, EffectiveCoefficientIsTheFrozenHarmonicMean) {
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  ASSERT_EQ(periods.size(), 3U);
  for (std::size_t p = 0; p < periods.size(); ++p) {
    const Json& frozen = Element(periods, p);
    const std::string name = Text(Member(frozen, "epsilon"));
    SCOPED_TRACE(name);
    const std::int64_t periods_in_unit = Denominator(name);
    const double eps = 1.0 / static_cast<double>(periods_in_unit);
    const double inverse_mean = Number(Member(frozen, "inverse_mean"));
    EXPECT_LE(std::fabs(inverse_mean - (1.0 / std::numbers::sqrt3)),
              kFrozenTolerance);
    const double harmonic_mean = 1.0 / inverse_mean;

    const auto a = [eps](double& x) {
      return 2.0 + std::sin(2.0 * std::numbers::pi * x / eps);
    };
    for (const std::int64_t count : {periods_in_unit, std::int64_t{1}}) {
      SCOPED_TRACE(testing::Message() << count << " periods");
      const extent_t nodes = kNodesPerPeriod * count;
      Result<UniformMesh> mesh =
          MakeUniformMesh(0.0, static_cast<double>(count) * eps, nodes,
                          MeshBoundary::kPeriodic);
      ASSERT_TRUE(mesh.ok());
      MultiscaleWork work;
      double effective = -1.0;
      const Status status = EffectiveCoefficient(a, *mesh, effective, work);
      ASSERT_TRUE(status.ok()) << status.message();
      ExpectRelative(effective, harmonic_mean, kTolerance);
      ExpectRelative(effective, std::numbers::sqrt3, kTolerance);
      EXPECT_EQ(work.coefficient_evaluations, nodes);
      EXPECT_EQ(work.effective_coefficients, 1);
      EXPECT_EQ(work.failed_effective_coefficients, 0);
    }
  }
}

}  // namespace
}  // namespace imce
