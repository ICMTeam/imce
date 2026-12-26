// SPDX-License-Identifier: Apache-2.0
// Helpers of the solvers.evolution tests: host vectors, the frozen
// references of benchmarks/references/B and C (written by reference_b.py
// and reference_c.py, which use no IMCE code; CTX-REF-B, CTX-REF-C) and the
// declaration research/interfaces/parity-evolution.json.
#ifndef IMCE_SOLVERS_EVOLUTION_TESTS_EVOLUTION_TEST_SUPPORT_H_
#define IMCE_SOLVERS_EVOLUTION_TESTS_EVOLUTION_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/solvers/evolution/reaction_diffusion.h"

namespace imce::evolution_test {

// The largest file read (expected.json of C has about 0.3 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;
// The observation points of C: x = j / 128.
inline constexpr std::int64_t kObservationIntervals = 128;

// Whether the test binary was compiled by the device compiler for a
// machine with the device (the CUDA build).
#ifdef IMCE_EVOLUTION_REQUIRE_DEVICE
inline constexpr bool kRequireDevice = true;
#else
inline constexpr bool kRequireDevice = false;
#endif

// A rank-1 view of `memory` (a vector the test owns), labelled `space`.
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
  return std::filesystem::path(IMCE_EVOLUTION_REPOSITORY) / relative;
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

inline std::int64_t Integer(const Json& value) {
  const Result<std::int64_t> number = value.AsInt64();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : -1;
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

// The frozen values u(t, j / 128), j = 0..128, of C's case (epsilon, delta)
// at the time t, each given as in expected.json ("1/4", "1/10", "1/10").
inline std::vector<double> FrozenSolution(const Json& expected,
                                          const std::string& epsilon,
                                          const std::string& delta,
                                          const std::string& time) {
  const Json& cases = Member(expected, "cases");
  for (std::size_t c = 0; c < cases.size(); ++c) {
    const Json& one = Element(cases, c);
    if (Text(Member(one, "epsilon")) != epsilon ||
        Text(Member(one, "delta")) != delta) {
      continue;
    }
    const Json& times = Member(one, "t");
    for (std::size_t k = 0; k < times.size(); ++k) {
      if (Text(Element(times, k)) != time) {
        continue;
      }
      std::vector<double> u;
      const Json& row = Element(Member(one, "u"), k);
      u.reserve(row.size());
      for (std::size_t j = 0; j < row.size(); ++j) {
        u.push_back(Number(Element(row, j)));
      }
      return u;
    }
  }
  ADD_FAILURE() << "no reference for " << epsilon << " " << delta << " "
                << time;
  return {};
}

// The largest |computed - frozen| at the interior observation points
// x = j / 128 (j = 1..127, nodes of a mesh of a multiple of 128 cells).
inline double ObservedError(const std::vector<double>& computed,
                            std::int64_t cells,
                            const std::vector<double>& frozen) {
  EXPECT_EQ(cells % kObservationIntervals, 0);
  EXPECT_EQ(frozen.size(), static_cast<std::size_t>(kObservationIntervals + 1));
  const std::int64_t stride = cells / kObservationIntervals;
  double error = 0.0;
  for (std::int64_t j = 1; j < kObservationIntervals; ++j) {
    const auto node = static_cast<std::size_t>((j * stride) - 1);
    const double difference =
        std::fabs(computed[node] - frozen[static_cast<std::size_t>(j)]);
    // A NaN would be dropped by fmax: a value that is not finite makes the
    // error infinite.
    if (!std::isfinite(computed[node]) || !std::isfinite(difference)) {
      ADD_FAILURE() << "a value that is not finite at node " << node;
      return std::numeric_limits<double>::infinity();
    }
    error = std::fmax(error, difference);
  }
  return error;
}

// A work record with every field nonzero and distinct, to show a call
// leaves it unchanged.
inline EvolutionWork SeededWork() {
  EvolutionWork work;
  work.space.coefficient_evaluations = 1;
  work.space.source_evaluations = 2;
  work.space.cells_assembled = 3;
  work.space.linear_solves = 31;
  work.space.linear_unknowns = 32;
  work.space.elliptic_solves = 33;
  work.space.failed_elliptic_solves = 34;
  work.time.steps = 4;
  work.time.failed_steps = 5;
  work.time.source_evaluations = 6;
  work.time.explicit_evaluations = 7;
  work.time.operator_applications = 8;
  work.time.stage_solves = 9;
  work.time.stage_unknowns = 10;
  work.time.solver_iterations = 11;
  work.time.residual_sum = 12.5;
  work.time.residual_max = 13.5;
  work.device_launches = 14;
  work.host_to_device_copies = 15;
  work.device_to_host_copies = 16;
  work.host_to_device_bytes = 17;
  work.device_to_host_bytes = 18;
  return work;
}

// Whether two work records are equal in every field.
inline void ExpectSameWork(const EvolutionWork& a, const EvolutionWork& b) {
  EXPECT_EQ(a.space.coefficient_evaluations, b.space.coefficient_evaluations);
  EXPECT_EQ(a.space.source_evaluations, b.space.source_evaluations);
  EXPECT_EQ(a.space.cells_assembled, b.space.cells_assembled);
  EXPECT_EQ(a.space.linear_solves, b.space.linear_solves);
  EXPECT_EQ(a.space.linear_unknowns, b.space.linear_unknowns);
  EXPECT_EQ(a.space.elliptic_solves, b.space.elliptic_solves);
  EXPECT_EQ(a.space.failed_elliptic_solves, b.space.failed_elliptic_solves);
  EXPECT_EQ(a.time.steps, b.time.steps);
  EXPECT_EQ(a.time.failed_steps, b.time.failed_steps);
  EXPECT_EQ(a.time.source_evaluations, b.time.source_evaluations);
  EXPECT_EQ(a.time.explicit_evaluations, b.time.explicit_evaluations);
  EXPECT_EQ(a.time.operator_applications, b.time.operator_applications);
  EXPECT_EQ(a.time.stage_solves, b.time.stage_solves);
  EXPECT_EQ(a.time.stage_unknowns, b.time.stage_unknowns);
  EXPECT_EQ(a.time.solver_iterations, b.time.solver_iterations);
  EXPECT_EQ(a.time.residual_sum, b.time.residual_sum);
  EXPECT_EQ(a.time.residual_max, b.time.residual_max);
  EXPECT_EQ(a.device_launches, b.device_launches);
  EXPECT_EQ(a.host_to_device_copies, b.host_to_device_copies);
  EXPECT_EQ(a.device_to_host_copies, b.device_to_host_copies);
  EXPECT_EQ(a.host_to_device_bytes, b.host_to_device_bytes);
  EXPECT_EQ(a.device_to_host_bytes, b.device_to_host_bytes);
}

}  // namespace imce::evolution_test

#endif  // IMCE_SOLVERS_EVOLUTION_TESTS_EVOLUTION_TEST_SUPPORT_H_
