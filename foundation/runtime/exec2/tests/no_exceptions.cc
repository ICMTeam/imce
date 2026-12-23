// SPDX-License-Identifier: Apache-2.0
// Compiled with exceptions disabled (CODING_STANDARD 3.8): includes the
// layer's umbrella header and instantiates each public template of
// execution model 2 on the host.
#include <cstdint>

#include "imce/foundation.h"

namespace imce::internal_exec2_no_exceptions {

Result<double> UseExecutionModel2() noexcept {
  const ExecutionContext context = ExecutionContext::Host();
  if (!ParallelFor(context, Range<3>(2, 3, 4), {},
                   [](index_t, index_t, index_t) {})
           .ok()) {
    return Status(ErrorCode::kInternal, "ParallelFor failed");
  }
  const Result<Located<double>> argmin = ParallelReduce(
      context, Range<2>(3, 4), {}, ArgMinReducer<double>{},
      [](index_t i, index_t j) { return static_cast<double>(i - j); });
  const Result<Located<int>> argmax =
      ParallelReduce(context, Range<1>(5), {}, ArgMaxReducer<int>{},
                     [](index_t i) { return static_cast<int>(i); });
  const Result<std::int64_t> joined = ParallelReduce(
      context.WithDeterminism(Determinism::kUnordered), Range<1>(5), {},
      MakeJoin(std::int64_t{0},
               [](std::int64_t a, std::int64_t b) { return a + b; }),
      [](index_t i) { return static_cast<std::int64_t>(i); });
  const Result<float> minimum =
      ParallelReduce(context, Range<1>(5), {}, MinReducer<float>{},
                     [](index_t i) { return static_cast<float>(i); });
  const Result<float> maximum =
      ParallelReduce(context, Range<1>(5), {}, MaxReducer<float>{},
                     [](index_t i) { return static_cast<float>(i); });
  if (!argmin.ok() || !argmax.ok() || !joined.ok() || !minimum.ok() ||
      !maximum.ok() || !Fence(context).ok()) {
    return Status(ErrorCode::kInternal, "a reduction failed");
  }
  return ParallelReduce(context, Range<1>(4), {}, SumReducer<double>{},
                        [](index_t i) { return static_cast<double>(i); });
}

}  // namespace imce::internal_exec2_no_exceptions
