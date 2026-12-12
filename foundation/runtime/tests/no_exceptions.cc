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
  Status status = ParallelFor(MemorySpace::kHost, 2, {view},
                              [=](index_t i) { view[i] = 1.0; });
  if (!status.ok()) {
    return status;
  }
  Result<double> sum = ParallelReduce(MemorySpace::kHost, 2, {view},
                                      [=](index_t i) { return view[i]; });
  if (!sum.ok()) {
    return sum.status();
  }
  status = LinearCombination(1.0, view, 1.0, view, view.Sub(0, 2));
  if (!status.ok()) {
    return status;
  }
  return Fence(MemorySpace::kHost);
}

}  // namespace
}  // namespace imce
