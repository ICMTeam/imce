// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.engine.solve.no_exceptions: the
// public header of engine.solve, through the layer's umbrella header, must
// compile without exceptions (CODING_STANDARD 3.8). The foundation
// umbrella provides the foundation types the calls use.
#include <string_view>

#include "imce/engine.h"
#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  SolveOptions options;
  options.provenance = {"v", "0123456789abcdef0123456789abcdef01234567"};
  const Result<SolveOutcome> outcome = Solve("{}", options);
  if (outcome.ok() || SolveEventKindName(SolveEventKind::kRun).empty()) {
    return Status(ErrorCode::kInternal, "unexpected");
  }
  return {};
}

}  // namespace
}  // namespace imce
