// SPDX-License-Identifier: Apache-2.0
// The two conformance prototypes of ADR 0012 item 7 (CTX-CUDA-PROTO),
// written as code of a layer above foundation: they use only the public
// interface of foundation.runtime (views, LinearCombination, ParallelFor and
// the IMCE_HOST_DEVICE annotation) and no vendor code. In the CUDA build the
// translation unit that includes this header is compiled by nvcc, so the
// same source runs on the host and on the device.
#ifndef IMCE_FOUNDATION_PROTOTYPES_CONFORMANCE_UPPER_PROTOTYPES_H_
#define IMCE_FOUNDATION_PROTOTYPES_CONFORMANCE_UPPER_PROTOTYPES_H_

#include <cmath>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce::conformance {

// Prototype A (fixed primitive): the forward difference
// out_i = (u_{i+1} - u_i) / h, i = 0, ..., out.size() - 1, computed by the
// primitive LinearCombination in the space of `out`.
// Refuses u.size() != out.size() + 1 with ErrorCode::kShape and an h that is
// zero or not finite with ErrorCode::kInvalidArgument; otherwise returns what
// LinearCombination returns (ErrorCode::kMemoryAccess for a view of another
// space, ErrorCode::kUnavailable for the device without one). Like
// LinearCombination, an accepted device call may return before the work has
// completed: Fence before reading or releasing the views.
inline Launched ForwardDifference(View<double> u, double h,
                                  View<double> out) noexcept {
  if (u.size() != out.size() + 1) {
    return Launched(Status(ErrorCode::kShape,
                           "a forward difference of n + 1 values has n"));
  }
  if (h == 0.0 || !std::isfinite(h)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "the step of a forward difference must be finite "
                           "and nonzero"));
  }
  return LinearCombination(1.0 / h, u.Sub(1, out.size()), -1.0 / h,
                           u.Sub(0, out.size()), out);
}

// Prototype B (upper-layer gather): on the periodic grid x_j = j,
// j = 0, ..., n - 1, with period n = u.size(), out_i is the linear
// interpolant of u at the departure point x_i - shifts_i, executed by
// ParallelFor in `space`. Refuses views of different sizes with
// ErrorCode::kShape; otherwise returns what ParallelFor returns
// (ErrorCode::kMemoryAccess for a view not in `space`,
// ErrorCode::kUnavailable for the device without one). An accepted device
// call may return before the work has completed: Fence before reading or
// releasing the views.
// Preconditions (not checked: the views may be in device memory): `out`
// shares no memory with `u` or `shifts` (each point reads values that
// another may write), and every shift is finite with |x_i - shifts_i| < 2^62.
inline Launched PeriodicGather(MemorySpace space, View<double> u,
                               View<double> shifts, View<double> out) noexcept {
  if (shifts.size() != u.size() || out.size() != u.size()) {
    return Launched(Status(ErrorCode::kShape,
                           "a periodic gather needs values, shifts and "
                           "results of one size"));
  }
  const index_t n = u.size();
  return ParallelFor(
      space, n, {u, shifts, out}, [=] IMCE_HOST_DEVICE(index_t i) {
        const double position = static_cast<double>(i) - shifts[i];
        // The floor of the position: truncation, one lower for a negative
        // position that is not an integer.
        auto cell = static_cast<index_t>(position);
        if (static_cast<double>(cell) > position) {
          --cell;
        }
        const double weight = position - static_cast<double>(cell);
        const index_t left = ((cell % n) + n) % n;
        const index_t right = (left + 1) % n;
        out[i] = ((1.0 - weight) * u[left]) + (weight * u[right]);
      });
}

}  // namespace imce::conformance

#endif  // IMCE_FOUNDATION_PROTOTYPES_CONFORMANCE_UPPER_PROTOTYPES_H_
