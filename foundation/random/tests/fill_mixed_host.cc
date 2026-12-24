// SPDX-License-Identifier: Apache-2.0
// The host-compiled translation unit of imce.foundation.random.fill_mixed.cuda
// (see fill_mixed.h): it instantiates the same fills as cuda/fill_mixed.cu.
#include <cstddef>
#include <cstdint>
#include <vector>

#include "fill_mixed.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/random/fill.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_random_test {
namespace {

template <class U, class Fill>
bool HostFill(index_t n, std::vector<U>& out, Fill fill) {
  Result<Array<U, 1>> array =
      CreateArray<U>(MemorySpace::kHost, *MakeExtents(n));
  if (!array.ok() || !fill(array->view()).ok()) {
    return false;
  }
  out.resize(static_cast<std::size_t>(n));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = array->view()(static_cast<index_t>(i));
  }
  return true;
}

}  // namespace

bool HostCompiledFills(const Philox4x32& engine, index_t n,
                       std::vector<std::uint32_t>& bits,
                       std::vector<float>& floats,
                       std::vector<double>& doubles) {
  return HostFill(n, bits,
                  [&](const auto& v) { return FillBits(engine, v); }) &&
         HostFill(
             n, floats,
             [&](const auto& v) { return FillUniform<float>(engine, v); }) &&
         HostFill(n, doubles, [&](const auto& v) {
           return FillUniform<double>(engine, v);
         });
}

std::vector<ErrorCode> HostCompiledDeviceCodes(
    const Philox4x32& engine, const ArrayView<std::uint32_t, 1>& bits,
    const ArrayView<float, 1>& floats, const ArrayView<double, 1>& doubles) {
  return {FillBits(engine, bits).code(),
          FillUniform<float>(engine, floats).code(),
          FillUniform<double>(engine, doubles).code()};
}

}  // namespace imce::internal_random_test
