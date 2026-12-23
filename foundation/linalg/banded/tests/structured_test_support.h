// SPDX-License-Identifier: Apache-2.0
// What the tests of the structured solves share, beyond the support of the
// foundation.linalg tests (linalg_test_support.h): the tolerance against the
// exact references, host memory labelled with a space for the refusals that
// precede any work, and bit patterns for comparisons that must see NaN.
#ifndef IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_TEST_SUPPORT_H_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_structured_test {

// The largest relative error accepted against the exact solutions
// (structured_reference.h): the largest difference over the largest
// magnitude of the solution. Every reference matrix has an infinity-norm
// condition number of at most 100, so a backward-stable solve in double
// errs by a small multiple of 100 * 2^-53, about 1.1e-14.
inline constexpr double kTolerance = 1e-13;

// A host-memory vector of `n` elements of `memory` from `offset`, labelled
// `space`, for the refusals that precede any work.
inline VectorView Labelled(std::vector<double>& memory, MemorySpace space,
                           index_t offset, index_t n) {
  return *MakeArrayView(View<double>(memory.data() + offset, n, space),
                        *MakeLayout(*MakeExtents(n)));
}

// Memory of `n` distinct values, 4, 5, 6, ...
inline std::vector<double> Distinct(std::size_t n) {
  std::vector<double> memory(n);
  for (std::size_t i = 0; i < n; ++i) {
    memory[i] = 4.0 + static_cast<double>(i);
  }
  return memory;
}

// The bits of `values`, so that unchanged NaN elements compare equal.
inline std::vector<std::uint64_t> Bits(const std::vector<double>& values) {
  std::vector<std::uint64_t> bits;
  bits.reserve(values.size());
  for (const double value : values) {
    bits.push_back(std::bit_cast<std::uint64_t>(value));
  }
  return bits;
}

}  // namespace imce::internal_structured_test

#endif  // IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_TEST_SUPPORT_H_
