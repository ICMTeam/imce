// SPDX-License-Identifier: Apache-2.0
// The host-compiled half of imce.foundation.random.fill_mixed.cuda
// (CTX-F-RANDOM, A2): fill_mixed_host.cc, compiled by the host compiler,
// and cuda/fill_mixed.cu, compiled by nvcc, both use fill.h in one program.
#ifndef IMCE_FOUNDATION_RANDOM_TESTS_FILL_MIXED_H_
#define IMCE_FOUNDATION_RANDOM_TESTS_FILL_MIXED_H_

#include <cstdint>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/engines.h"

namespace imce::internal_random_test {

// The host fills of n elements made by FillBits and FillUniform in the
// host-compiled translation unit; false when a fill is refused.
bool HostCompiledFills(const Philox4x32& engine, index_t n,
                       std::vector<std::uint32_t>& bits,
                       std::vector<float>& floats,
                       std::vector<double>& doubles);

// The code that FillBits, FillUniform<float> and FillUniform<double> of the
// host-compiled translation unit return for views labelled device (each
// must be ErrorCode::kUnavailable there).
std::vector<ErrorCode> HostCompiledDeviceCodes(
    const Philox4x32& engine, const ArrayView<std::uint32_t, 1>& bits,
    const ArrayView<float, 1>& floats, const ArrayView<double, 1>& doubles);

}  // namespace imce::internal_random_test

#endif  // IMCE_FOUNDATION_RANDOM_TESTS_FILL_MIXED_H_
