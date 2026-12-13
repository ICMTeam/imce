// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.runtime.no_exceptions:
// the public headers of foundation.runtime, and each public template, must
// compile without exceptions (CODING_STANDARD 3.8).
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryTemplate() {
  Result<Buffer<double>> buffer = CreateBuffer<double>(MemorySpace::kHost, 2);
  if (!buffer.ok()) {
    return buffer.status();
  }
  Result<Buffer<double>> other = CreateBuffer<double>(MemorySpace::kHost, 2);
  if (!other.ok()) {
    return other.status();
  }
  Status copied = Copy(*buffer, *other);
  if (!copied.ok()) {
    return copied;
  }
  const View<double> view = buffer->view();
  const Launched launched = ParallelFor(MemorySpace::kHost, 2, {view},
                                        [=](index_t i) { view[i] = 1.0; });
  if (!launched.ok()) {
    return launched.status();
  }
  Result<double> sum = ParallelReduce(MemorySpace::kHost, 2, {view},
                                      [=](index_t i) { return view[i]; });
  if (!sum.ok()) {
    return sum.status();
  }
  const Launched combined =
      LinearCombination(1.0, view, 1.0, view, view.Sub(0, 2));
  if (!combined.ok()) {
    return combined.status();
  }
  return Fence(MemorySpace::kHost);
}

}  // namespace
}  // namespace imce
