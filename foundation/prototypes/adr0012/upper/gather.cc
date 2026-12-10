// SPDX-License-Identifier: Apache-2.0
// Prototype B: an upper-layer gather written as a portable loop body.
// When the build has CUDA this translation unit is compiled by nvcc, yet
// it contains no vendor code.
#include <cmath>
#include <cstddef>

#include "imce/adr0012/exec.h"
#include "upper.h"

namespace imce::adr0012::upper {

Status PeriodicGather(Space space, View u, View shift, View out) {
  if (u.size == 0 || shift.size != out.size) {
    return Status::kSizeMismatch;
  }
  const std::size_t n = u.size;
  return ParallelFor(space, out.size, {u, shift, out},
                     [=] IMCE_HOST_DEVICE(std::size_t i) {
                       const auto period = static_cast<double>(n);
                       double x = static_cast<double>(i) - shift[i];
                       x -= period * std::floor(x / period);
                       const auto j = static_cast<std::size_t>(x);
                       const double t = x - static_cast<double>(j);
                       const std::size_t k = j + 1 == n ? 0 : j + 1;
                       out[i] = u[j] + (t * (u[k] - u[j]));
                     });
}

}  // namespace imce::adr0012::upper
