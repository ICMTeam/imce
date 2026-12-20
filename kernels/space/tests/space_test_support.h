// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.space tests: host vectors, meshes, the solve of
// one problem with its outputs, and observed orders.
#ifndef IMCE_KERNELS_SPACE_TESTS_SPACE_TEST_SUPPORT_H_
#define IMCE_KERNELS_SPACE_TESTS_SPACE_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce::space_test {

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

// A rank-1 view of `size` elements of `memory` from `offset`.
inline ArrayView<double, 1> PartOf(std::vector<double>& memory,
                                   std::size_t offset, extent_t size) {
  const View<double> elements(memory.data() + offset, size, MemorySpace::kHost);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

inline UniformMesh Mesh(double lower, double upper, extent_t cells) {
  Result<UniformMesh> mesh = MakeUniformMesh(lower, upper, cells);
  EXPECT_TRUE(mesh.ok()) << mesh.status().message();
  return *mesh;
}

// The outputs of one SolveElliptic() call on `cells` cells of [0, 1].
struct Solved {
  UniformMesh mesh;
  std::vector<double> solution;
  std::vector<double> flux;
  std::vector<double> scratch;
  SpaceWork work;
  Status status;
};

template <class A, class F>
Solved Solve(extent_t cells, A coefficient, F source, double left = 0.0,
             double right = 0.0, EllipticOptions options = {}) {
  Solved out{Mesh(0.0, 1.0, cells),
             std::vector<double>(static_cast<std::size_t>(cells) + 1, 0.0),
             std::vector<double>(static_cast<std::size_t>(cells), 0.0),
             std::vector<double>(static_cast<std::size_t>(cells) + 1, 0.0),
             SpaceWork{},
             Status::Ok()};
  out.status = SolveElliptic(out.mesh, coefficient, source, left, right,
                             options, ViewOf(out.solution), ViewOf(out.flux),
                             ViewOf(out.scratch), out.work);
  return out;
}

// log2(coarse / fine): the observed order of a halving of h.
inline double Order(double coarse, double fine) {
  return std::log2(coarse / fine);
}

}  // namespace imce::space_test

#endif  // IMCE_KERNELS_SPACE_TESTS_SPACE_TEST_SUPPORT_H_
