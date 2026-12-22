// SPDX-License-Identifier: Apache-2.0
// The spatial, algebraic and model-error estimators on benchmark B and on a
// manufactured solution (CTX-K-ESTIMATE-SPACE A1 and A2).
//
// True errors come from outside IMCE: on B from the frozen references of
// benchmarks/references/B/expected.json (period-split quadrature of
// reference_b.py, CTX-REF-B), whose SHA-256 the test first checks against
// research/interfaces/ref-B.json and estimate-space.json
// (OVL-REFB-ESTIMATE); on the manufactured problem from the exact solution
// u = sin(pi x), a = 2 + sin(2 pi x / lambda), f = -(a u')', zero end
// values. Solutions come from SolveElliptic() of kernels.space and are
// observed per quantity of interest (QoI): the solution at the observation
// points (RecoverSolution()), its mean (the integral of the piecewise
// linear interpolant), and the recovered gradient and flux at the points
// (B: the frozen points x = j eps / 16; manufactured: (3 j + 1) / 120,
// j = 0..39). Each observation carries the algebraic bound of
// BoundTridiagonalAlgebraicError() on the system assembled by the test
// from the scheme's formulas (node bound for solution and mean, flux bound
// for the flux, flux bound / a_min for the gradient). Mesh doubling uses
// order 2, tolerance 0.25 on the observed order, the floor 64 (4N) 2^-52,
// and the resolved cells 16 / eps (B) or 40 (manufactured).
//
// A1, effectivity (E3): per QoI a safety factor s = max(1, 1 / minimum
// effectivity) is set on calibration cases (manufactured, lambda = 0.3 and
// 0.17, coarse N = 40, 80, 160) and the effectivity (estimate / true error
// of the finest observation) is reported per QoI as minimum, median and
// maximum on the disjoint test cases (manufactured, lambda = 0.23 and 0.13,
// coarse N = 40, 80, 160; B, coarse N = (16 / eps) k, k = 1, 2, 4). A1,
// control (E4): ControlMeshDoubling() from the resolved mesh with at most
// 2^15 cells, s = 1 and tolerances 1e-3, 1e-5, 1e-7, 1e-9 counts its met,
// not met and unavailable outcomes, false successes (met, true error of
// the assessed observation above the tolerance) and false failures. On B
// the recovered gradient and flux change between meshes only at the level
// of rounding (kernels/space/tests/reference_test.cc), so their estimate is
// unavailable, not a number.
//
// A2: the coarse model is the same solver with the effective coefficient
// of kernels.multiscale (64 nodes of one period), observed on 8, 16 and
// 32 cells, its frozen exact solution u_0 giving its discretisation error.
// Under the hypotheses of B (period eps, a whole number of periods,
// 1 <= a <= 3, delta* = 1e-14, F = 1, and Q = 1/2 since q_0 = 1/2 - x,
// benchmarks.md) BoundPeriodicModelError() bounds the frozen model error
// of every QoI at every period, and DecideCoarseTarget() meets a target
// only where the bound plus the coarse estimate is within it; there the
// true total error of the coarse solution against the frozen u_eps is
// within it, and without the bound no target is met.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "estimate_space_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/kernels/estimate/algebraic.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/model_error.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/effective.h"
#include "imce/kernels/multiscale/work.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce {
namespace {

using estimate_space_test::AssembleTwoPoint;
using estimate_space_test::TwoPointSystem;
using estimate_space_test::Value;
using estimate_space_test::ViewOf;

constexpr double kPi = std::numbers::pi;
// The largest file read (expected.json has about 0.2 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;
// Noise floor of a difference on a mesh of 4N cells: this many times
// 4N 2^-52 (the data are of order 1).
constexpr double kFloorFactor = 64.0;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_ESTIMATE_SPACE_REPOSITORY) / relative;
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

std::vector<double> Numbers(const Json& array) {
  std::vector<double> out;
  for (std::size_t i = 0; i < array.size(); ++i) {
    const Result<const Json*> element = array.At(i);
    EXPECT_TRUE(element.ok());
    out.push_back(element.ok() ? Number(**element) : std::nan(""));
  }
  return out;
}

// The frozen observation points, written as rationals "p/q" (or "p"):
// p / q, rounded once.
std::vector<double> Rationals(const Json& array) {
  std::vector<double> out;
  for (std::size_t i = 0; i < array.size(); ++i) {
    const Result<const Json*> element = array.At(i);
    EXPECT_TRUE(element.ok());
    const std::string text = element.ok() ? Text(**element) : "nan";
    const std::size_t slash = text.find('/');
    out.push_back(slash == std::string::npos
                      ? std::stod(text)
                      : std::stod(text.substr(0, slash)) /
                            std::stod(text.substr(slash + 1)));
  }
  return out;
}

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

TEST(FrozenReferencesB, AreTheFilesEstimateSpaceJsonRecords) {
  const Json ref_b = ReadJson("research/interfaces/ref-B.json");
  const Json mine = ReadJson("research/interfaces/estimate-space.json");
  EXPECT_EQ(Text(Member(mine, "reference_sha256")),
            Text(Member(ref_b, "sha256")));
  EXPECT_EQ(Text(Member(mine, "reference_path")), "benchmarks/references/B");
  EXPECT_EQ(Text(Member(ref_b, "path")), "benchmarks/references/B");
  const Json& files = Member(mine, "reference_files");
  ASSERT_EQ(files.size(), 2U);
  for (const std::string_view name : {"cases.json", "expected.json"}) {
    const std::string digest =
        FileSha256(std::string("benchmarks/references/B/") += name);
    EXPECT_EQ(Text(Member(files, name)), digest) << name;
    EXPECT_EQ(Text(Member(Member(ref_b, "files"), name)), digest) << name;
  }
}

enum class Qoi : std::uint8_t { kSolution, kMean, kGradient, kFlux };
constexpr Qoi kQois[] = {Qoi::kSolution, Qoi::kMean, Qoi::kGradient,
                         Qoi::kFlux};
constexpr const char* kQoiNames[] = {"solution", "mean", "gradient", "flux"};

const char* Name(Qoi qoi) { return kQoiNames[static_cast<int>(qoi)]; }

struct Problem {
  std::string name;
  std::function<double(double)> a;
  std::function<double(double)> f;
  double a_min = 1.0;
  std::vector<double> points;
  std::vector<double> u;
  std::vector<double> gradient;
  std::vector<double> flux;
  double mean = 0.0;
  std::int64_t resolved = 1;
};

const std::vector<double>& Exact(const Problem& p, Qoi qoi) {
  static const std::vector<double> none;
  switch (qoi) {
    case Qoi::kSolution:
      return p.u;
    case Qoi::kGradient:
      return p.gradient;
    case Qoi::kFlux:
      return p.flux;
    case Qoi::kMean:
      break;
  }
  return none;
}

std::vector<Problem> FrozenB() {
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  std::vector<Problem> out;
  for (std::size_t i = 0; i < periods.size(); ++i) {
    const Json& period = **periods.At(i);
    const std::string name = Text(Member(period, "epsilon"));
    const double eps = 1.0 / std::stod(name.substr(name.find('/') + 1));
    const Json& observation = Member(period, "observation");
    Problem p;
    p.name = "B eps=" + name;
    p.a = [eps](double x) { return 2.0 + std::sin(2.0 * kPi * x / eps); };
    p.f = [](double /*x*/) { return 1.0; };
    p.points = Rationals(Member(observation, "x"));
    p.u = Numbers(Member(observation, "u_eps"));
    p.gradient = Numbers(Member(observation, "du_eps"));
    p.flux = Numbers(Member(observation, "q_eps"));
    p.mean = Number(Member(Member(period, "mean"), "u_eps"));
    p.resolved = static_cast<std::int64_t>(std::lround(16.0 / eps));
    out.push_back(std::move(p));
  }
  EXPECT_EQ(out.size(), 3U);
  return out;
}

Problem Manufactured(double lambda) {
  Problem p;
  p.name = "manufactured lambda=" + std::to_string(lambda);
  const double w = 2.0 * kPi / lambda;
  p.a = [w](double x) { return 2.0 + std::sin(w * x); };
  p.f = [w](double x) {
    const double a = 2.0 + std::sin(w * x);
    const double da = w * std::cos(w * x);
    return -((da * kPi * std::cos(kPi * x)) -
             (a * kPi * kPi * std::sin(kPi * x)));
  };
  for (int j = 0; j < 40; ++j) {
    const double x = ((3.0 * j) + 1.0) / 120.0;
    p.points.push_back(x);
    p.u.push_back(std::sin(kPi * x));
    p.gradient.push_back(kPi * std::cos(kPi * x));
    p.flux.push_back((2.0 + std::sin(w * x)) * kPi * std::cos(kPi * x));
  }
  p.mean = 2.0 / kPi;
  p.resolved = 40;
  return p;
}

struct Observer {
  const Problem* problem;
  Qoi qoi;
  SpaceWork space_work;
  SpatialEstimateWork bound_work;

  Status operator()(std::int64_t cells, const ObservationView& out,
                    double& algebraic) noexcept {
    const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells);
    if (!mesh.ok()) {
      return mesh.status();
    }
    const auto n = static_cast<std::size_t>(cells);
    std::vector<double> u(n + 1);
    std::vector<double> q(n);
    std::vector<double> scratch(n + 1);
    auto a = [this](double& x) { return problem->a(x); };
    auto f = [this](double& x) { return problem->f(x); };
    Status status = SolveElliptic(*mesh, a, f, 0.0, 0.0, {}, ViewOf(u),
                                  ViewOf(q), ViewOf(scratch), space_work);
    if (!status.ok()) {
      return status;
    }
    status = Observe(*mesh, u, q, out);
    if (!status.ok()) {
      return status;
    }
    TwoPointSystem system = AssembleTwoPoint(cells, problem->a, problem->f);
    TridiagonalAlgebraicBound bound;
    status = BoundTridiagonalAlgebraicError(ViewOf(system.conductances),
                                            ViewOf(system.loads), ViewOf(u),
                                            bound, bound_work);
    if (!status.ok()) {
      return status;
    }
    if (qoi == Qoi::kSolution || qoi == Qoi::kMean) {
      algebraic = bound.solution;
    } else if (qoi == Qoi::kFlux) {
      algebraic = bound.flux;
    } else {
      algebraic = bound.flux / problem->a_min;
    }
    return Status::Ok();
  }

  Status Observe(const UniformMesh& mesh, std::vector<double>& u,
                 std::vector<double>& q, const ObservationView& out) {
    auto a = [this](double& x) { return problem->a(x); };
    auto f = [this](double& x) { return problem->f(x); };
    if (qoi == Qoi::kMean) {
      double sum = 0.0;
      for (std::size_t i = 0; i + 1 < u.size(); ++i) {
        sum += 0.5 * (u[i] + u[i + 1]);
      }
      out(0) = sum / static_cast<double>(mesh.cells());
      return Status::Ok();
    }
    for (std::size_t j = 0; j < problem->points.size(); ++j) {
      const double x = problem->points[j];
      double value = 0.0;
      Status status = Status::Ok();
      if (qoi == Qoi::kSolution) {
        status = RecoverSolution(mesh, ViewOf(u), x, value);
      } else if (qoi == Qoi::kGradient) {
        status =
            RecoverGradient(mesh, ViewOf(q), a, f, {}, x, value, space_work);
      } else {
        status = RecoverFlux(mesh, ViewOf(q), f, {}, x, value, space_work);
      }
      if (!status.ok()) {
        return status;
      }
      out(static_cast<extent_t>(j)) = value;
    }
    return Status::Ok();
  }
};

extent_t Values(const Problem& p, Qoi qoi) {
  return qoi == Qoi::kMean ? 1 : static_cast<extent_t>(p.points.size());
}

double TrueError(const Problem& p, Qoi qoi, std::int64_t cells) {
  Result<MeshDoublingWorkspace> workspace =
      CreateMeshDoublingWorkspace(Values(p, qoi));
  EXPECT_TRUE(workspace.ok());
  Observer observer{&p, qoi, {}, {}};
  double algebraic = 0.0;
  const ObservationView out = workspace->level(0);
  EXPECT_TRUE(observer(cells, out, algebraic).ok());
  if (qoi == Qoi::kMean) {
    return std::fabs(out(0) - p.mean);
  }
  const std::vector<double>& exact = Exact(p, qoi);
  double error = 0.0;
  for (std::size_t j = 0; j < exact.size(); ++j) {
    error =
        std::max(error, std::fabs(out(static_cast<extent_t>(j)) - exact[j]));
  }
  return error;
}

MeshDoublingRequest EstimateRequest(const Problem& p, std::int64_t coarse,
                                    double safety) {
  MeshDoublingRequest request;
  request.order = 2;
  request.coarse_cells = coarse;
  request.resolved_cells = p.resolved;
  request.order_tolerance = 0.25;
  request.difference_floor =
      kFloorFactor * static_cast<double>(4 * coarse) * 0x1p-52;
  request.safety = safety;
  return request;
}

SpatialAssessment Assess(const Problem& p, Qoi qoi, std::int64_t coarse,
                         double safety) {
  Result<MeshDoublingWorkspace> workspace =
      CreateMeshDoublingWorkspace(Values(p, qoi));
  EXPECT_TRUE(workspace.ok());
  Observer observer{&p, qoi, {}, {}};
  SpatialAssessment assessment;
  SpatialEstimateWork work;
  EXPECT_TRUE(EstimateMeshDoubling(EstimateRequest(p, coarse, safety), observer,
                                   *workspace, assessment, work)
                  .ok());
  return assessment;
}

struct Summary {
  double min = 0.0;
  double median = 0.0;
  double max = 0.0;
  int available = 0;
  int unavailable = 0;
};

Summary Summarise(std::vector<double> values, int unavailable) {
  Summary s;
  s.available = static_cast<int>(values.size());
  s.unavailable = unavailable;
  if (values.empty()) {
    return s;
  }
  std::sort(values.begin(), values.end());
  s.min = values.front();
  s.max = values.back();
  const std::size_t n = values.size();
  s.median = (n % 2 == 1) ? values[n / 2]
                          : 0.5 * (values[(n / 2) - 1] + values[n / 2]);
  return s;
}

Summary Effectivities(const std::vector<const Problem*>& problems,
                      const std::vector<std::int64_t>& multipliers, Qoi qoi,
                      double safety) {
  std::vector<double> values;
  int unavailable = 0;
  for (const Problem* p : problems) {
    for (const std::int64_t k : multipliers) {
      const std::int64_t coarse = p->resolved * k;
      const SpatialAssessment a = Assess(*p, qoi, coarse, safety);
      if (!a.available()) {
        ++unavailable;
        std::printf("  %s %s N=%lld unavailable reason %d\n", Name(qoi),
                    p->name.c_str(), static_cast<long long>(coarse),
                    static_cast<int>(a.reason()));
        continue;
      }
      const double error = TrueError(*p, qoi, a.cells());
      values.push_back(Value(a.estimate()) / error);
      std::printf(
          "  %s %s N=%lld order %.3f eta %.3e alg %.2e error %.3e "
          "eff %.4f\n",
          Name(qoi), p->name.c_str(), static_cast<long long>(coarse),
          Value(a.observed_order()), Value(a.estimate()), Value(a.algebraic()),
          error, Value(a.estimate()) / error);
    }
  }
  return Summarise(values, unavailable);
}

TEST(SpatialEstimate, EffectivityPerQoi) {
  const std::vector<Problem> b = FrozenB();
  const std::vector<Problem> manufactured{Manufactured(0.3), Manufactured(0.17),
                                          Manufactured(0.23),
                                          Manufactured(0.13)};
  const std::vector<const Problem*> calibration{manufactured.data(),
                                                &manufactured[1]};
  std::vector<const Problem*> test{&manufactured[2], &manufactured[3]};
  for (const Problem& p : b) {
    test.push_back(&p);
  }
  // Per QoI: available and unavailable test cases, and the largest
  // accepted test effectivity. The solution and mean reach 7 on B at
  // eps = 1/64 on 16384 cells, where the algebraic bound (R/4 times the
  // summed residual allowance, 5e-10) exceeds the discretisation error.
  struct Expected {
    int available;
    int unavailable;
    double max;
  };
  const Expected expected[] = {
      {15, 0, 10.0}, {15, 0, 10.0}, {3, 12, 1.1}, {3, 12, 1.1}};
  for (const Qoi qoi : kQois) {
    const Summary raw = Effectivities(calibration, {1, 2, 4}, qoi, 1.0);
    EXPECT_EQ(raw.available, 6) << Name(qoi);
    const double safety = std::max(1.0, 1.0 / raw.min);
    const Summary tested = Effectivities(test, {1, 2, 4}, qoi, safety);
    std::printf(
        "%s: calibration min %.4f (%d cases) safety %.4f; test "
        "min/median/max %.4f/%.4f/%.4f (%d available, %d not)\n",
        Name(qoi), raw.min, raw.available, safety, tested.min, tested.median,
        tested.max, tested.available, tested.unavailable);
    const std::string key = Name(qoi);
    RecordProperty(key + "_safety", std::to_string(safety));
    RecordProperty(key + "_test_min", std::to_string(tested.min));
    RecordProperty(key + "_test_median", std::to_string(tested.median));
    RecordProperty(key + "_test_max", std::to_string(tested.max));
    const Expected& e = expected[static_cast<int>(qoi)];
    EXPECT_EQ(tested.available, e.available) << key;
    EXPECT_EQ(tested.unavailable, e.unavailable) << key;
    EXPECT_GE(tested.min, 1.0) << key;
    EXPECT_LE(tested.max, e.max) << key;
  }
}

// Controls one QoI of one problem to `tolerance` from its resolved mesh
// with at most 2^15 cells; returns whether the decision was a false
// success (met, true error above the tolerance) or a false failure (not
// met or unavailable, true error of the last assessed mesh within it).
struct ControlCounts {
  int met = 0;
  int not_met = 0;
  int unavailable = 0;
  int false_successes = 0;
  int false_failures = 0;
};

void Control(const Problem& p, Qoi qoi, double safety, double tolerance,
             ControlCounts& counts) {
  Result<MeshDoublingWorkspace> workspace =
      CreateMeshDoublingWorkspace(Values(p, qoi));
  ASSERT_TRUE(workspace.ok());
  Observer observer{&p, qoi, {}, {}};
  MeshControlRequest request;
  request.estimate = EstimateRequest(p, p.resolved, safety);
  request.tolerance = tolerance;
  request.max_cells = std::int64_t{1} << 15;
  MeshControlResult result;
  SpatialEstimateWork work;
  ASSERT_TRUE(
      ControlMeshDoubling(request, observer, *workspace, result, work).ok());
  const double error = TrueError(p, qoi, result.assessment.cells());
  const bool within = error <= tolerance;
  switch (result.outcome) {
    case ControlOutcome::kMet:
      ++counts.met;
      counts.false_successes += within ? 0 : 1;
      break;
    case ControlOutcome::kNotMet:
      ++counts.not_met;
      counts.false_failures += within ? 1 : 0;
      break;
    case ControlOutcome::kUnavailable:
      ++counts.unavailable;
      counts.false_failures += within ? 1 : 0;
      break;
  }
  std::printf("  control %s %s tol %.0e: outcome %d cells %lld error %.3e\n",
              Name(qoi), p.name.c_str(), tolerance,
              static_cast<int>(result.outcome),
              static_cast<long long>(result.assessment.cells()), error);
}

TEST(SpatialEstimate, ControlHasNoFalseSuccess) {
  const std::vector<Problem> b = FrozenB();
  const std::vector<Problem> manufactured{Manufactured(0.23),
                                          Manufactured(0.13)};
  std::vector<const Problem*> problems{manufactured.data(), &manufactured[1]};
  for (const Problem& p : b) {
    problems.push_back(&p);
  }
  // Met, not met, unavailable and false failures per QoI (20 controls
  // each); B's gradient and flux are never available.
  const int expected[4][4] = {
      {18, 2, 0, 0}, {18, 2, 0, 0}, {4, 2, 14, 15}, {4, 2, 14, 14}};
  for (const Qoi qoi : kQois) {
    ControlCounts counts;
    for (const Problem* p : problems) {
      for (const double tolerance : {1e-3, 1e-5, 1e-7, 1e-9}) {
        Control(*p, qoi, 1.0, tolerance, counts);
      }
    }
    std::printf(
        "%s: met %d, not met %d, unavailable %d, false successes "
        "%d, false failures %d\n",
        Name(qoi), counts.met, counts.not_met, counts.unavailable,
        counts.false_successes, counts.false_failures);
    const std::string key = Name(qoi);
    RecordProperty(key + "_false_successes", counts.false_successes);
    RecordProperty(key + "_false_failures", counts.false_failures);
    EXPECT_EQ(counts.false_successes, 0) << key;
    const int* e = expected[static_cast<int>(qoi)];
    EXPECT_EQ(counts.met, e[0]) << key;
    EXPECT_EQ(counts.not_met, e[1]) << key;
    EXPECT_EQ(counts.unavailable, e[2]) << key;
    EXPECT_EQ(counts.false_failures, e[3]) << key;
  }
}

// The coarse model of B at one period: the effective coefficient from
// kernels.multiscale (64 nodes of one period), the same solver, and the
// frozen u_0 values as the exact solution of that model.
Problem CoarseB(const Problem& fine, const Json& period, double eps,
                double& effective) {
  MultiscaleWork multiscale_work;
  const Result<UniformMesh> cell =
      MakeUniformMesh(0.0, eps, 64, MeshBoundary::kPeriodic);
  EXPECT_TRUE(cell.ok());
  EXPECT_TRUE(EffectiveCoefficient([&fine](double& y) { return fine.a(y); },
                                   *cell, effective, multiscale_work)
                  .ok());
  const Json& observation = Member(period, "observation");
  Problem p;
  p.name = fine.name + " coarse";
  p.a = [effective](double /*x*/) { return effective; };
  p.f = [](double /*x*/) { return 1.0; };
  p.a_min = effective;
  p.points = fine.points;
  p.u = Numbers(Member(observation, "u_0"));
  p.gradient = Numbers(Member(observation, "du_0"));
  p.flux = Numbers(Member(observation, "q_0"));
  p.mean = Number(Member(Member(period, "mean"), "u_0"));
  p.resolved = 1;
  return p;
}

TEST(CoarseModel, CarriesModelErrorEvidenceOnB) {
  const std::vector<Problem> b = FrozenB();
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  const ModelQuantity quantities[] = {
      ModelQuantity::kSolution, ModelQuantity::kMean, ModelQuantity::kGradient,
      ModelQuantity::kFlux};
  const char* frozen_keys[] = {"pointwise", "mean", "gradient", "flux"};
  int met[4] = {0, 0, 0, 0};
  for (std::size_t i = 0; i < b.size(); ++i) {
    const Json& period = **periods.At(i);
    const double eps =
        1.0 / std::stod(b[i].name.substr(b[i].name.find('/') + 1));
    double effective = 0.0;
    const Problem coarse = CoarseB(b[i], period, eps, effective);
    PeriodicModelHypotheses h;
    h.lower = 0.0;
    h.upper = 1.0;
    h.period = eps;
    h.whole_periods = true;
    h.coefficient_min = 1.0;
    h.coefficient_max = 3.0;
    h.effective = effective;
    h.inverse_mean_error = 1e-14;
    h.source_max = 1.0;
    h.flux_max = 0.5;
    ModelErrorAssessment model;
    SpatialEstimateWork work;
    ASSERT_TRUE(BoundPeriodicModelError(h, model, work).ok());
    for (std::size_t k = 0; k < 4; ++k) {
      const Qoi qoi = kQois[k];
      const double frozen =
          Number(Member(Member(period, "model_error"), frozen_keys[k]));
      const double bound = Value(model.bound(quantities[k]));
      EXPECT_GE(bound, frozen) << b[i].name << " " << Name(qoi);
      const SpatialAssessment disc = Assess(coarse, qoi, 8, 1.0);
      const double disc_error = TrueError(coarse, qoi, 32);
      // The coarse solution is exact up to rounding in gradient and flux
      // (constant coefficient and source): no estimate there.
      const bool smooth = qoi == Qoi::kSolution || qoi == Qoi::kMean;
      EXPECT_EQ(disc.available(), smooth) << b[i].name << " " << Name(qoi);
      if (smooth) {
        // The mean of the quadratic u_0 converges exactly at order 2, so
        // its estimate equals its error up to rounding: 0.99 allows that.
        EXPECT_GE(Value(disc.estimate()), 0.99 * disc_error);
        EXPECT_LE(Value(disc.estimate()), 1.5 * disc_error);
      }
      std::printf(
          "  coarse %s %s: model bound %.4e frozen %.4e (x%.1f); "
          "disc %s %.3e error %.3e\n",
          b[i].name.c_str(), Name(qoi), bound, frozen, bound / frozen,
          disc.available() ? "eta" : "unavailable",
          disc.estimate().value_or(0.0), disc_error);
      for (const double tolerance : {0.25, 0.05, 0.02, 0.005}) {
        const TargetDecision decision =
            *DecideCoarseTarget(model, quantities[k], disc, tolerance);
        EXPECT_EQ(*DecideCoarseTarget(ModelErrorAssessment(), quantities[k],
                                      disc, tolerance),
                  TargetDecision::kUnavailable);
        // The true total error of the coarse solution on 32 cells against
        // the finite-scale reference.
        const double total =
            TrueError(Problem{coarse.name, coarse.a, coarse.f, coarse.a_min,
                              coarse.points, b[i].u, b[i].gradient, b[i].flux,
                              b[i].mean, 1},
                      qoi, 32);
        std::printf("    tol %.3f decision %d total %.3e\n", tolerance,
                    static_cast<int>(decision), total);
        if (decision == TargetDecision::kMet) {
          EXPECT_LE(total, tolerance) << b[i].name << " " << Name(qoi);
          ++met[k];
        }
      }
    }
  }
  // Solution and mean: 0.25 at every period, 0.05 and 0.02 at eps = 1/64
  // (bounds 0.211, 0.053 and 0.013 plus the coarse estimate 1e-4);
  // gradient and flux: none (no coarse estimate).
  EXPECT_EQ(met[0], 5);
  EXPECT_EQ(met[1], 5);
  EXPECT_EQ(met[2], 0);
  EXPECT_EQ(met[3], 0);
}

}  // namespace
}  // namespace imce
