// SPDX-License-Identifier: Apache-2.0
// Separate spatial and temporal orders on benchmark C (CTX-K-SEMIDISCRETE
// A1). The expected values are the frozen references of
// benchmarks/references/C/expected.json (reference_c.py, CTX-REF-C); none
// comes from IMCE. The test first checks that it reads the frozen files:
// their SHA-256 equals research/interfaces/ref-C.json. The design orders
// are those of the mathematics: 2 in space (the conservative scheme at the
// nodes), 1 for IMEX Euler and 2 for ARS(2,2,2) in time.
//
// The error is the largest |u_h - u| over the interior observation points
// x = j / 128 (nodes of every mesh used), for every case (eps, delta) of
// {1/4, 1/16} x {1/10, 1/100}, every method and both splittings of
// c_problem.h (the reaction implicit, or explicit as in an IMEX scheme).
//
// - Space: at t = 1 with M steps of [0, 1] (IMEX Euler M = 2048,
//   ARS(2,2,2) M = 256), N = 128, 256, ..., 2048 cells. Each observed order
//   log2(e_N / e_2N) must be within kOrderTolerance of 2, and the temporal part
//   must be negligible: the largest change of the observed values from M to 2M
//   steps on 2N cells is at most kSeparation times e_2N.
// - Time: at t = delta (an initial-layer time of expected.json) on
//   N = 32768 cells, M steps of [0, delta] in the band of each method
//   (IMEX Euler M = 8, ..., 128; ARS(2,2,2) M = 8, 16, 32). Each
//   observed order log2(e_M / e_2M) must be within kOrderTolerance of the
//   method's order, and the spatial part must be negligible: the largest
//   change of the observed values from N / 2 to N cells at 2M steps is at
//   most kSeparation times e_2M.
//
// The bands were chosen once from the error tables (printed by the test);
// every error in them stays above 1e3 times the reference allowance of u.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "c_problem.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/kernels/time/imex.h"

namespace imce {
namespace {

using c_test::Element;
using c_test::FileSha256;
using c_test::FindReference;
using c_test::Integrate;
using c_test::Integration;
using c_test::MakeProblem;
using c_test::Member;
using c_test::Number;
using c_test::ObservedDifference;
using c_test::ObservedError;
using c_test::Problem;
using c_test::ReadJson;
using c_test::Reference;
using c_test::Split;
using c_test::Text;

// Observed orders must be within this of the design order.
constexpr double kOrderTolerance = 0.1;
// The other component of the error must change the observed values by at
// most this fraction of the error that is measured.
constexpr double kSeparation = 0.05;
// Every error in the bands stays above this multiple of the reference
// error allowance of u (about 1.6e-15).
constexpr double kAllowanceFactor = 1e3;

constexpr int kSpaceOrder = 2;
constexpr int kEulerOrder = 1;
constexpr int kArsOrder = 2;

constexpr const char* kEpsilons[] = {"1/4", "1/16"};
constexpr const char* kDeltas[] = {"1/10", "1/100"};
constexpr Split kSplits[] = {Split::kImplicit, Split::kExplicitReaction};
constexpr ImexMethod kMethods[] = {ImexMethod::kImexEuler,
                                   ImexMethod::kImexArs222};

double Allowance(const Json& expected) {
  return Number(Member(Member(expected, "reference_error_allowance"), "u"));
}

TEST(FrozenReferencesC, AreTheFilesRefCJsonRecords) {
  const Json ref_c = ReadJson("research/interfaces/ref-C.json");
  EXPECT_EQ(Text(Member(ref_c, "path")), "benchmarks/references/C");
  for (const char* name : {"cases.json", "expected.json"}) {
    EXPECT_EQ(Text(Member(Member(ref_c, "files"), name)),
              FileSha256(std::string("benchmarks/references/C/") + name))
        << name;
  }
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  EXPECT_EQ(Member(expected, "cases").size(), 4U);
  EXPECT_EQ(Member(expected, "x").size(), 129U);
  EXPECT_EQ(Text(Element(Member(expected, "x"), 128)), "1");
}

TEST(DesignOrders, AreTheMethodsOrders) {
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexEuler).order, kEulerOrder);
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexArs222).order, kArsOrder);
}

TEST(SemidiscreteOrdersC, Space) {
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  const double floor = kAllowanceFactor * Allowance(expected);
  const extent_t meshes[] = {128, 256, 512, 1024, 2048};
  for (const char* eps : kEpsilons) {
    for (const char* delta : kDeltas) {
      const Reference ref = FindReference(expected, eps, delta, "1");
      std::vector<Problem> problems;
      for (const extent_t cells : meshes) {
        problems.push_back(MakeProblem(ref.epsilon, ref.delta, cells));
      }
      for (const ImexMethod method : kMethods) {
        const std::int64_t steps =
            method == ImexMethod::kImexEuler ? 2048 : 256;
        for (const Split split : kSplits) {
          std::vector<double> errors;
          std::vector<std::vector<double>> values;
          for (const Problem& p : problems) {
            Integration run = Integrate(p, method, split, 1.0, steps);
            errors.push_back(ObservedError(run.u, p.cells, ref));
            values.push_back(std::move(run.u));
            std::printf(
                "space eps=%s delta=%s method=%d split=%d N=%ld "
                "error=%.6e\n",
                eps, delta, static_cast<int>(method), static_cast<int>(split),
                static_cast<long>(p.cells), errors.back());
            EXPECT_GT(errors.back(), floor);
          }
          for (std::size_t k = 0; k + 1 < errors.size(); ++k) {
            const double order = std::log2(errors[k] / errors[k + 1]);
            EXPECT_NEAR(order, kSpaceOrder, kOrderTolerance)
                << eps << " " << delta << " N=" << meshes[k];
            const Problem& fine = problems[k + 1];
            const Integration twice =
                Integrate(fine, method, split, 1.0, 2 * steps);
            const double change = ObservedDifference(values[k + 1], fine.cells,
                                                     twice.u, fine.cells);
            EXPECT_LE(change, kSeparation * errors[k + 1])
                << eps << " " << delta << " N=" << fine.cells;
            std::printf("  order=%.4f temporal change/error=%.4f\n", order,
                        change / errors[k + 1]);
          }
        }
      }
    }
  }
}

TEST(SemidiscreteOrdersC, Time) {
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  const double floor = kAllowanceFactor * Allowance(expected);
  constexpr extent_t kCells = 32768;
  for (const char* eps : kEpsilons) {
    for (const char* delta : kDeltas) {
      // t = delta, the initial-layer time s = 1.
      const Reference ref = FindReference(expected, eps, delta, delta);
      const Problem fine = MakeProblem(ref.epsilon, ref.delta, kCells);
      const Problem coarse = MakeProblem(ref.epsilon, ref.delta, kCells / 2);
      for (const ImexMethod method : kMethods) {
        const bool euler = method == ImexMethod::kImexEuler;
        const std::vector<std::int64_t> band =
            euler ? std::vector<std::int64_t>{8, 16, 32, 64, 128}
                  : std::vector<std::int64_t>{8, 16, 32};
        const int design = euler ? kEulerOrder : kArsOrder;
        for (const Split split : kSplits) {
          std::vector<double> errors;
          std::vector<std::vector<double>> values;
          for (const std::int64_t steps : band) {
            Integration run = Integrate(fine, method, split, ref.t, steps);
            errors.push_back(ObservedError(run.u, kCells, ref));
            values.push_back(std::move(run.u));
            std::printf(
                "time eps=%s delta=%s method=%d split=%d M=%ld "
                "error=%.6e\n",
                eps, delta, static_cast<int>(method), static_cast<int>(split),
                static_cast<long>(steps), errors.back());
            EXPECT_GT(errors.back(), floor);
          }
          for (std::size_t k = 0; k + 1 < errors.size(); ++k) {
            const double order = std::log2(errors[k] / errors[k + 1]);
            EXPECT_NEAR(order, design, kOrderTolerance)
                << eps << " " << delta << " M=" << band[k];
            const Integration half =
                Integrate(coarse, method, split, ref.t, band[k + 1]);
            const double change =
                ObservedDifference(values[k + 1], kCells, half.u, coarse.cells);
            EXPECT_LE(change, kSeparation * errors[k + 1])
                << eps << " " << delta << " M=" << band[k + 1];
            std::printf("  order=%.4f spatial change/error=%.4f\n", order,
                        change / errors[k + 1]);
          }
        }
      }
    }
  }
}

}  // namespace
}  // namespace imce
