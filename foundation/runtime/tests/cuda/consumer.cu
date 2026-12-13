// SPDX-License-Identifier: Apache-2.0
// A CUDA consumer of foundation.runtime (CTX-F-RUNTIME): compiled by nvcc
// with only what IMCE::foundation carries, it runs prototype A of ADR 0012
// on the device and exits with 0 when the result is [2, 4, 8].
#include "imce/foundation.h"

int main() {
  using imce::MemorySpace;
  imce::Result<imce::Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, 4);
  imce::Result<imce::Buffer<double>> u =
      imce::CreateBuffer<double>(MemorySpace::kDevice, 4);
  imce::Result<imce::Buffer<double>> out =
      imce::CreateBuffer<double>(MemorySpace::kDevice, 3);
  imce::Result<imce::Buffer<double>> result =
      imce::CreateBuffer<double>(MemorySpace::kHost, 3);
  if (!host.ok() || !u.ok() || !out.ok() || !result.ok()) {
    return 1;
  }
  const double values[4] = {1, 2, 4, 8};
  for (imce::index_t i = 0; i < 4; ++i) {
    host->view()[i] = values[i];
  }
  const double h = 0.5;
  if (!imce::Copy(*host, *u).ok() ||
      !imce::LinearCombination(1.0 / h, u->view().Sub(1, 3), -1.0 / h,
                               u->view().Sub(0, 3), out->view())
           .ok() ||
      !imce::Fence(MemorySpace::kDevice).ok() ||
      !imce::Copy(*out, *result).ok()) {
    return 1;
  }
  const imce::View<double> r = result->view();
  return r[0] == 2.0 && r[1] == 4.0 && r[2] == 8.0 ? 0 : 1;
}
