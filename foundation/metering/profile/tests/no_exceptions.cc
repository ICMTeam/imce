// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by
// imce.foundation.metering.profile.no_exceptions: the public headers of the
// profiler and the benchmark harness, through the layer's umbrella header,
// must compile without exceptions (CODING_STANDARD 3.8).
#include <array>
#include <cstdio>
#include <string>
#include <string_view>

#include "imce/foundation.h"

namespace imce {
namespace {

class NoCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "none";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "none.case";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize /*size*/) noexcept override {
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override { return "none"; }
  [[nodiscard]] Status Run() noexcept override { return Status::Ok(); }
  [[nodiscard]] Status Check() noexcept override { return Status::Ok(); }
};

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
  NoCase one;
  std::FILE* const out = stdout;
  if (!parsed.ok() || !SummarizeSamples(samples).ok() ||
      !RunBenchmark(one, SteadyClock(), *parsed, &profiler.value()).ok() ||
      !BenchmarkResultsJson({}, BenchmarkEnvironment{}).ok() ||
      !RunBenchmarkSuite({}, *parsed, BenchmarkEnvironment{}, SteadyClock(),
                         out)
           .ok()) {
    return Status(ErrorCode::kInternal, "benchmark");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
