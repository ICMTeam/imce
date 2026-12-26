// SPDX-License-Identifier: Apache-2.0
// solvers.evolution: the host and device paths of SolveReactionDiffusion()
// agree within the tolerance research/interfaces/parity-evolution.json
// declares, and every copy between the spaces is counted (CTX-S-EVOLUTION,
// A1).
//
// The test reads the declaration (memory spaces, tolerance,
// within_tolerance, transfers). In the CUDA build (compiled by nvcc from
// cuda/parity_test.cu, IMCE_EVOLUTION_REQUIRE_DEVICE) it solves every case
// of C (epsilon 1/4 and 1/16, delta 1/10 and 1/100, T = delta) with both
// methods on several (N, M) in both spaces, and checks that the values
// agree within the declared tolerance at every interior node, that the
// device path copies the system to the device five times and the state
// back once, with the declared bytes, whatever M, while the host path
// copies nothing, and that both count the same integration work. In the
// CPU-only builds the device path is refused with ErrorCode::kUnavailable.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "evolution_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/time/imex.h"
#include "imce/solvers/evolution/reaction_diffusion.h"

namespace imce::evolution_test {
namespace {

struct Declared {
  double tolerance = std::nan("");
  bool within = false;
};

Declared ReadDeclared() {
  const Json declared = ReadJson("research/interfaces/parity-evolution.json");
  const Json& spaces = Member(declared, "memory_spaces");
  EXPECT_EQ(spaces.size(), 2U);
  EXPECT_EQ(Text(Element(spaces, 0)), "host");
  EXPECT_EQ(Text(Element(spaces, 1)), "device");
  const Json& transfers = Member(declared, "transfers");
  EXPECT_EQ(Integer(Member(transfers, "host_to_device_copies")), 5);
  EXPECT_EQ(Integer(Member(transfers, "device_to_host_copies")), 1);
  EXPECT_EQ(Integer(Member(transfers, "per_step")), 0);
  EXPECT_EQ(Text(Member(transfers, "host_to_device_bytes")), "8 (5 N - 5)");
  EXPECT_EQ(Text(Member(transfers, "device_to_host_bytes")), "8 N");
  Declared out;
  out.tolerance = Number(Member(Member(declared, "tolerance"), "absolute"));
  const Result<bool> within = Member(declared, "within_tolerance").AsBool();
  EXPECT_TRUE(within.ok());
  out.within = within.ok() && *within;
  return out;
}

TEST(EvolutionParity, DeclarationIsComplete) {
  const Declared declared = ReadDeclared();
  EXPECT_TRUE(std::isfinite(declared.tolerance));
  EXPECT_GE(declared.tolerance, 0.0);
  EXPECT_TRUE(declared.within);
}

struct Outcome {
  Status status;
  std::vector<double> u;
  EvolutionWork work;
};

Outcome Solve(EvolutionRequest request, MemorySpace space) {
  request.space = space;
  // NaN until written, so that an unwritten node cannot pass.
  std::vector<double> u(static_cast<std::size_t>(request.cells - 1),
                        std::numeric_limits<double>::quiet_NaN());
  EvolutionWork work;
  Status status = SolveReactionDiffusion(request, ViewOf(u), work);
  return Outcome{std::move(status), std::move(u), work};
}

TEST(EvolutionParity, HostAndDeviceAgreeWithinTheDeclaredTolerance) {
  if (!kRequireDevice) {
    EvolutionRequest request;
    const Outcome device = Solve(request, MemorySpace::kDevice);
    EXPECT_EQ(device.status.code(), ErrorCode::kUnavailable);
    return;
  }
  const Declared declared = ReadDeclared();
  struct Mesh {
    std::int64_t cells;
    std::int64_t steps;
  };
  double largest = 0.0;
  int cases = 0;
  for (const std::string epsilon : {"1/4", "1/16"}) {
    for (const std::string delta : {"1/10", "1/100"}) {
      for (const ImexMethod method :
           {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
        for (const Mesh mesh : {Mesh{2, 1}, Mesh{128, 2}, Mesh{128, 64},
                                Mesh{1024, 16}, Mesh{2048, 64}}) {
          EvolutionRequest request;
          request.epsilon = Rational(epsilon);
          request.delta = Rational(delta);
          request.method = method;
          request.final_time = request.delta;
          request.cells = mesh.cells;
          request.steps = mesh.steps;
          const Outcome host = Solve(request, MemorySpace::kHost);
          const Outcome device = Solve(request, MemorySpace::kDevice);
          ASSERT_TRUE(host.status.ok()) << host.status.message();
          ASSERT_TRUE(device.status.ok()) << device.status.message();
          ++cases;
          double difference = 0.0;
          for (std::size_t j = 0; j < host.u.size(); ++j) {
            // fmax drops a NaN: both values must be finite.
            ASSERT_TRUE(std::isfinite(host.u[j])) << j;
            ASSERT_TRUE(std::isfinite(device.u[j])) << j;
            difference =
                std::fmax(difference, std::fabs(host.u[j] - device.u[j]));
          }
          largest = std::fmax(largest, difference);
          EXPECT_LE(difference, declared.tolerance)
              << epsilon << " " << delta << " " << static_cast<int>(method)
              << " N " << mesh.cells << " M " << mesh.steps;
          // Transfers: five copies up, one back, whatever M.
          const std::int64_t n = mesh.cells - 1;
          EXPECT_EQ(device.work.host_to_device_copies, 5);
          EXPECT_EQ(device.work.host_to_device_bytes,
                    8 * ((5 * mesh.cells) - 5));
          EXPECT_EQ(device.work.device_to_host_copies, 1);
          EXPECT_EQ(device.work.device_to_host_bytes, 8 * mesh.cells);
          EXPECT_EQ(host.work.host_to_device_copies, 0);
          EXPECT_EQ(host.work.device_to_host_copies, 0);
          EXPECT_EQ(host.work.host_to_device_bytes, 0);
          EXPECT_EQ(host.work.device_to_host_bytes, 0);
          EXPECT_EQ(host.work.device_launches, 0);
          // Launches: a right-hand side and a solve per stage.
          const std::int64_t stages = method == ImexMethod::kImexEuler ? 1 : 2;
          EXPECT_EQ(device.work.device_launches, 2 * stages * mesh.steps);
          // The same integration work on both paths.
          EXPECT_EQ(device.work.time.steps, host.work.time.steps);
          EXPECT_EQ(device.work.time.steps, mesh.steps);
          EXPECT_EQ(device.work.time.failed_steps, 0);
          EXPECT_EQ(device.work.time.stage_solves, host.work.time.stage_solves);
          EXPECT_EQ(device.work.time.stage_unknowns,
                    host.work.time.stage_unknowns);
          EXPECT_EQ(device.work.time.stage_unknowns, stages * mesh.steps * n);
          EXPECT_EQ(device.work.time.source_evaluations,
                    host.work.time.source_evaluations);
          EXPECT_EQ(device.work.time.operator_applications,
                    host.work.time.operator_applications);
          EXPECT_EQ(device.work.space.coefficient_evaluations,
                    host.work.space.coefficient_evaluations);
          EXPECT_EQ(device.work.space.source_evaluations,
                    host.work.space.source_evaluations);
          EXPECT_EQ(device.work.space.cells_assembled,
                    host.work.space.cells_assembled);
        }
      }
    }
  }
  EXPECT_EQ(cases, 40);
  EXPECT_TRUE(declared.within);
  std::printf(
      "largest host-device difference over %d cases: %.3e "
      "(declared tolerance %.3e)\n",
      cases, largest, declared.tolerance);
}

}  // namespace
}  // namespace imce::evolution_test
