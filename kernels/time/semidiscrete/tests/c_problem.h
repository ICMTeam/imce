// SPDX-License-Identifier: Apache-2.0
// Benchmark C for the tests of kernels.time.semidiscrete: the frozen
// references of benchmarks/references/C (written by reference_c.py, which
// uses no IMCE code; CTX-REF-C), and the semidiscrete problem built with
// kernels.space.semidiscrete.
//
// The problem is u_t - (a u_x)_x = -u/delta + f on [0, 1], u = 0 at both
// ends, u(0, x) = 2 g(x), a = 2 + sin(2 pi x / eps),
// g = sin(pi x) + eps sin(2 pi x / eps), b = 1 + exp(-t/delta) and, as
// expected.json's source states, f = g/delta - b (a' g' + a g''). With the
// interior node values u_j, the operator D of AssembleDiffusionOperator()
// and the control-volume averages G0 of g and G1 of a' g' + a g''
// (AssembleControlVolumeAverages()), the semidiscrete system is
//   u' = -D u - u/delta + G0/delta - b(t) G1.
// Two splittings are integrated: "implicit", A = D + I/delta with no
// explicit term, and "split", A = D with E(t, u) = -u/delta explicit; both
// take g(t) = G0/delta - b(t) G1.
#ifndef IMCE_KERNELS_TIME_SEMIDISCRETE_TESTS_C_PROBLEM_H_
#define IMCE_KERNELS_TIME_SEMIDISCRETE_TESTS_C_PROBLEM_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/semidiscrete.h"
#include "imce/kernels/space/work.h"
#include "imce/kernels/time/imex.h"

namespace imce::c_test {

// The observation points x = j / 128 (expected.json).
inline constexpr extent_t kObservationIntervals = 128;
// The largest file read (expected.json has about 0.3 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                                   MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_SEMIDISCRETE_REPOSITORY) / relative;
}

inline Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

inline const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline const Json& Element(const Json& array, std::size_t i) {
  const Result<const Json*> found = array.At(i);
  EXPECT_TRUE(found.ok()) << i;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

inline double Number(const Json& value) {
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

inline std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

// The rational "p/q" (or "p") as a double, p / q rounded once.
inline double Rational(const std::string& text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string::npos) {
    return static_cast<double>(std::stoll(text));
  }
  return static_cast<double>(std::stoll(text.substr(0, slash))) /
         static_cast<double>(std::stoll(text.substr(slash + 1)));
}

// The frozen reference values of one case at one time: u(t, j / 128).
struct Reference {
  double epsilon = 0.0;
  double delta = 0.0;
  double t = 0.0;
  std::vector<double> u;
};

// The frozen values of the case (epsilon, delta), given as in
// expected.json ("1/4", "1/10"), at the time given as there ("1").
inline Reference FindReference(const Json& expected, const std::string& eps,
                               const std::string& delta,
                               const std::string& time) {
  const Json& cases = Member(expected, "cases");
  for (std::size_t c = 0; c < cases.size(); ++c) {
    const Json& one = Element(cases, c);
    if (Text(Member(one, "epsilon")) != eps ||
        Text(Member(one, "delta")) != delta) {
      continue;
    }
    const Json& times = Member(one, "t");
    for (std::size_t k = 0; k < times.size(); ++k) {
      if (Text(Element(times, k)) != time) {
        continue;
      }
      Reference out{Rational(eps), Rational(delta), Rational(time), {}};
      const Json& row = Element(Member(one, "u"), k);
      for (std::size_t j = 0; j < row.size(); ++j) {
        out.u.push_back(Number(Element(row, j)));
      }
      return out;
    }
  }
  ADD_FAILURE() << "no reference for " << eps << " " << delta << " " << time;
  return {};
}

inline double Coefficient(double eps, double x) {
  return 2.0 + std::sin(2.0 * std::numbers::pi * x / eps);
}

inline double G(double eps, double x) {
  return std::sin(std::numbers::pi * x) +
         (eps * std::sin(2.0 * std::numbers::pi * x / eps));
}

// a' g' + a g'' = (a g')', written out.
inline double Flux(double eps, double x) {
  const double pi = std::numbers::pi;
  const double w = 2.0 * pi / eps;
  const double a = 2.0 + std::sin(w * x);
  const double a1 = w * std::cos(w * x);
  const double g1 = (pi * std::cos(pi * x)) + (eps * w * std::cos(w * x));
  const double g2 =
      (-pi * pi * std::sin(pi * x)) - (eps * w * w * std::sin(w * x));
  return (a1 * g1) + (a * g2);
}

// The semidiscrete problem of one case on `cells` cells.
struct Problem {
  double epsilon = 0.0;
  double delta = 0.0;
  extent_t cells = 0;
  std::vector<double> diffusion;  // diagonal of D
  std::vector<double> off;        // off-diagonal of D
  std::vector<double> reaction;   // diagonal of D + I / delta
  std::vector<double> g0;         // averages of g
  std::vector<double> g1;         // averages of a' g' + a g''
  std::vector<double> initial;    // 2 g at the interior nodes
};

inline Problem MakeProblem(double eps, double delta, extent_t cells) {
  const auto n = static_cast<std::size_t>(cells - 1);
  Problem p{eps,
            delta,
            cells,
            std::vector<double>(n),
            std::vector<double>(n - 1),
            std::vector<double>(n),
            std::vector<double>(n),
            std::vector<double>(n),
            std::vector<double>(n)};
  const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells);
  EXPECT_TRUE(mesh.ok());
  SpaceWork work;
  const EllipticOptions options;
  EXPECT_TRUE(AssembleDiffusionOperator(
                  *mesh, [eps](double& x) { return Coefficient(eps, x); },
                  options, ViewOf(p.diffusion), ViewOf(p.off), work)
                  .ok());
  EXPECT_TRUE(AssembleControlVolumeAverages(
                  *mesh, [eps](double& x) { return G(eps, x); }, options,
                  ViewOf(p.g0), work)
                  .ok());
  EXPECT_TRUE(AssembleControlVolumeAverages(
                  *mesh, [eps](double& x) { return Flux(eps, x); }, options,
                  ViewOf(p.g1), work)
                  .ok());
  for (std::size_t j = 0; j < n; ++j) {
    p.reaction[j] = p.diffusion[j] + (1.0 / delta);
    p.initial[j] = 2.0 * G(eps, mesh->Node(static_cast<index_t>(j) + 1));
  }
  return p;
}

// How a run splits the problem.
enum class Split : std::uint8_t { kImplicit, kExplicitReaction };

// The result of one integration of a Problem.
struct Integration {
  std::vector<double> u;
  ImexWork work;
  Status status;
};

inline Integration Integrate(const Problem& p, ImexMethod method, Split split,
                             double t1, std::int64_t steps,
                             const StageSolveOptions& solve = {}) {
  Integration out{p.initial, ImexWork{}, Status::Ok()};
  const auto n = static_cast<extent_t>(p.initial.size());
  std::vector<double> diagonal =
      split == Split::kImplicit ? p.reaction : p.diffusion;
  std::vector<double> off = p.off;
  std::vector<double> scratch(
      static_cast<std::size_t>(kImexScratchVectors * n));
  const SymmetricTridiagonalView op{ViewOf(diagonal), ViewOf(off)};
  const double delta = p.delta;
  const auto source = [&p, delta](double t,
                                  const ArrayView<double, 1>& g) noexcept {
    const double b = 1.0 + std::exp(-t / delta);
    for (index_t j = 0; j < g.size(); ++j) {
      const auto k = static_cast<std::size_t>(j);
      g(j) = (p.g0[k] / delta) - (b * p.g1[k]);
    }
    return Status::Ok();
  };
  const auto reaction = [delta](double, const ArrayView<double, 1>& u,
                                const ArrayView<double, 1>& e) noexcept {
    for (index_t j = 0; j < u.size(); ++j) {
      e(j) = -u(j) / delta;
    }
    return Status::Ok();
  };
  out.status =
      split == Split::kImplicit
          ? IntegrateImex(method, op, source, NoExplicitTerm{}, 0.0, t1, steps,
                          solve, ViewOf(out.u), ViewOf(scratch), out.work)
          : IntegrateImex(method, op, source, reaction, 0.0, t1, steps, solve,
                          ViewOf(out.u), ViewOf(scratch), out.work);
  EXPECT_TRUE(out.status.ok()) << out.status.message();
  return out;
}

// The largest |u_h - u| over the interior observation points j / 128,
// j = 1..127 (nodes of the mesh: `cells` is a multiple of 128). Both end
// values are exactly 0 in the scheme and within the reference allowance
// of 0 in expected.json.
inline double ObservedError(const std::vector<double>& u, extent_t cells,
                            const Reference& reference) {
  const extent_t stride = cells / kObservationIntervals;
  EXPECT_EQ(stride * kObservationIntervals, cells);
  double error = 0.0;
  for (extent_t j = 1; j < kObservationIntervals; ++j) {
    const auto node = static_cast<std::size_t>((j * stride) - 1);
    error = std::fmax(
        error, std::abs(u[node] - reference.u[static_cast<std::size_t>(j)]));
  }
  return error;
}

// The largest |u - v| over the interior observation points of two runs
// on meshes of `cells_u` and `cells_v` cells.
inline double ObservedDifference(const std::vector<double>& u, extent_t cells_u,
                                 const std::vector<double>& v,
                                 extent_t cells_v) {
  double difference = 0.0;
  for (extent_t j = 1; j < kObservationIntervals; ++j) {
    const auto iu =
        static_cast<std::size_t>((j * (cells_u / kObservationIntervals)) - 1);
    const auto iv =
        static_cast<std::size_t>((j * (cells_v / kObservationIntervals)) - 1);
    difference = std::fmax(difference, std::abs(u[iu] - v[iv]));
  }
  return difference;
}

}  // namespace imce::c_test

#endif  // IMCE_KERNELS_TIME_SEMIDISCRETE_TESTS_C_PROBLEM_H_
