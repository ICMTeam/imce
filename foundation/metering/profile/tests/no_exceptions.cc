// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.metering.profile.no_exceptions: the public headers of the
// profiler and the benchmark harness, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8).
#include <array>
#include <cstdio>
#include <string_view>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  ProfilerOptions options;
  options.memory = &SystemMemoryProbe();
  Result<Profiler> profiler = MakeProfiler(SteadyClock(), options);
  if (!profiler.ok()) {
    return profiler.status();
  }
  {
    const ScopedRegion region(&profiler.value(), "region");
    if (!region.status().ok()) {
      return region.status();
    }
  }
  if (!profiler->Enter("a").ok() || !profiler->Exit("a").ok() ||
      !profiler->Count("c", 1).ok() || !profiler->Report().ok() ||
      !profiler->TraceJson().ok() || !profiler->WriteTrace("t.json").ok() ||
      !WriteFileAtomically("f.txt", "text").ok()) {
    return Status(ErrorCode::kInternal, "profiler");
  }
  const std::array<std::string_view, 1> arguments = {"--list"};
  const Result<BenchmarkOptions> parsed = ParseBenchmarkArguments(arguments);
  const std::array<Nanoseconds, 1> samples = {Nanoseconds(1)};
  if (!parsed.ok() || !SummarizeSamples(samples).ok() ||
      !BenchmarkResultsJson({}, BenchmarkEnvironment{}).ok() ||
      !RunBenchmarkSuite({}, *parsed, BenchmarkEnvironment{}, SteadyClock(),
                         stdout)
           .ok()) {
    return Status(ErrorCode::kInternal, "benchmark");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
