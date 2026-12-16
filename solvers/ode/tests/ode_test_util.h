// SPDX-License-Identifier: Apache-2.0
// Helpers of the tests of solvers.ode: host vectors over std::vector
// memory, the exact solution of the relaxation model, and the frozen
// references of benchmark A (benchmarks/references/A).
#ifndef IMCE_SOLVERS_ODE_TESTS_ODE_TEST_UTIL_H_
#define IMCE_SOLVERS_ODE_TESTS_ODE_TEST_UTIL_H_

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/time/method.h"

namespace imce::ode_test {

// The largest file read (expected.json has about 0.2 MB).
inline constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_ODE_REPOSITORY) / relative;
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

inline std::string Text(const Json& object, std::string_view key) {
  const Result<std::string_view> text = Member(object, key).AsString();
  EXPECT_TRUE(text.ok()) << key;
  return text.ok() ? std::string(*text) : std::string();
}

inline double Number(const Json& object, std::string_view key) {
  const Result<double> number = Member(object, key).AsNumber();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : std::nan("");
}

inline std::int64_t Integer(const Json& object, std::string_view key) {
  const Result<std::int64_t> number = Member(object, key).AsInt64();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : -1;
}

// A host vector of doubles that owns its memory.
class HostVector {
 public:
  explicit HostVector(std::vector<double> values)
      : values_(std::move(values)) {}
  HostVector(std::size_t size, double value) : values_(size, value) {}

  [[nodiscard]] ArrayView<double, 1> view(
      MemorySpace space = MemorySpace::kHost) {
    const Result<Extents<1>> extents =
        MakeExtents(static_cast<extent_t>(values_.size()));
    const Result<Layout<1>> layout = MakeLayout(*extents, LayoutLeft{});
    Result<ArrayView<double, 1>> view =
        MakeArrayView(View<double>(values_.data(),
                                   static_cast<index_t>(values_.size()), space),
                      *layout);
    EXPECT_TRUE(view.ok());
    return *view;
  }
  [[nodiscard]] const std::vector<double>& values() const { return values_; }

 private:
  std::vector<double> values_;
};

// The exact solution of the model on [0, 1] with u(0) = 2:
// cos t + exp(-t/eps).
inline double Exact(double t, double eps) {
  return std::cos(t) + std::exp(-t / eps);
}

// The enumerator of each frozen method id (written here).
inline OdeMethod MethodNamed(std::string_view id) {
  if (id == "forward_euler") {
    return OdeMethod::kForwardEuler;
  }
  if (id == "backward_euler") {
    return OdeMethod::kBackwardEuler;
  }
  EXPECT_EQ(id, "heun_euler_21");
  return OdeMethod::kHeunEuler21;
}

// The frozen observation times of one eps.
inline std::vector<double> ObservationTimes(const Json& expected,
                                            const std::string& eps) {
  const Json& set = Member(Member(expected, "observation_sets"), eps);
  const Json& times = Member(set, "t");
  EXPECT_EQ(static_cast<std::int64_t>(times.size()), Integer(set, "count"));
  std::vector<double> out;
  out.reserve(times.size());
  for (std::size_t i = 0; i < times.size(); ++i) {
    out.push_back(*(*times.At(i))->AsNumber());
  }
  return out;
}

// The bits of a double, for bitwise comparisons.
inline std::uint64_t Bits(double value) {
  return std::bit_cast<std::uint64_t>(value);
}

}  // namespace imce::ode_test

#endif  // IMCE_SOLVERS_ODE_TESTS_ODE_TEST_UTIL_H_
