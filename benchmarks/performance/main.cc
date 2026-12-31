// SPDX-License-Identifier: Apache-2.0
// The performance benchmark suite of the foundation layer (CTX-F-PERF):
// `imce_benchmarks [--size=small|default] [--repetitions=N] [--warmup=N]
// [--filter=TEXT] [--out=PATH] [--trace=PATH] [--list]`. Exit code 0 when
// every selected case passed its check, 1 when a case failed, 2 for
// invalid arguments or any other failure (the message on stderr).
#include <cstddef>
#include <cstdio>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cases.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/profile/benchmark.h"

namespace imce {
namespace {

constexpr int kExitPassed = 0;
constexpr int kExitCaseFailed = 1;
constexpr int kExitError = 2;

// The compiler and its version, as the result file records it.
[[nodiscard]] std::string CompilerName() {
#ifdef __clang__
  return std::string("clang ") + __clang_version__;
#elif defined(__GNUC__)
  return std::string("gcc ") + __VERSION__;
#else
  return "unknown";
#endif
}

[[nodiscard]] int Fail(std::string_view message) noexcept {
  std::fprintf(stderr, "imce_benchmarks: %.*s\n",
               static_cast<int>(message.size()), message.data());
  return kExitError;
}

[[nodiscard]] int RunSuite(std::span<char*> arguments) {
  std::vector<std::string_view> words;
  words.reserve(arguments.size());
  for (const char* argument : arguments) {
    words.emplace_back(argument);
  }
  const Result<BenchmarkOptions> options = ParseBenchmarkArguments(words);
  if (!options.ok()) {
    return Fail(options.status().message());
  }
  BenchmarkCases cases;
  AddReduceCases(cases);
  AddBlas1Cases(cases);
  AddBlas2Cases(cases);
  AddBlas3Cases(cases);
  AddTridiagonalCases(cases);
  AddBandedCases(cases);
  AddFactorCases(cases);
  AddSparseCases(cases);
  AddRandomCases(cases);
  AddFftCases(cases);
  std::vector<BenchmarkCase*> pointers;
  pointers.reserve(cases.size());
  for (const std::unique_ptr<BenchmarkCase>& benchmark : cases) {
    pointers.push_back(benchmark.get());
  }
  const BenchmarkEnvironment environment{
      CompilerName(), IMCE_BENCHMARK_BUILD_TYPE, IMCE_BENCHMARK_CXX_FLAGS};
  const Status status =
      RunBenchmarkSuite(pointers, *options, environment, SteadyClock(), stdout);
  if (status.ok()) {
    return kExitPassed;
  }
  if (status.code() == ErrorCode::kNumerical) {
    return kExitCaseFailed;
  }
  return Fail(status.message());
}

}  // namespace
}  // namespace imce

int main(int argc, char** argv) {
  try {
    const std::span<char*> all(argv, static_cast<std::size_t>(argc));
    return imce::RunSuite(all.subspan(all.empty() ? 0 : 1));
  } catch (const std::exception& error) {
    return imce::Fail(error.what());
  }
}
