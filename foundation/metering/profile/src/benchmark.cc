// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/metering/profile/benchmark.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/profile/profiler.h"
#include "utf8_internal.h"

namespace imce {
namespace internal_metering_benchmark {
namespace {

constexpr std::int64_t kMaxCount = 1000000;
constexpr std::int64_t kSampleLimit = std::int64_t{1} << 50;

Status BadArgument(std::string_view argument, std::string_view why) {
  std::string message = "benchmark option ";
  message.append(argument);
  message += ": ";
  message.append(why);
  return Status(ErrorCode::kInvalidArgument, message);
}

// The decimal number `text` if it is digits only (leading zeros allowed)
// and in [low, high], high < 2^62.
bool ParseCount(std::string_view text, std::int64_t low, std::int64_t high,
                std::int64_t& value) noexcept {
  if (text.empty()) {
    return false;
  }
  std::int64_t parsed = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') {
      return false;
    }
    parsed = (parsed * 10) + (c - '0');
    if (parsed > high) {
      return false;
    }
  }
  if (parsed < low || parsed > high) {
    return false;
  }
  value = parsed;
  return true;
}

// The median of the sorted `values`.
double SortedMedian(const std::vector<double>& values) noexcept {
  const std::size_t n = values.size();
  if (n % 2 == 1) {
    return values[n / 2];
  }
  return (values[(n / 2) - 1] + values[n / 2]) / 2.0;
}

// Appends `text` as a JSON string; a byte that does not begin a
// well-formed UTF-8 sequence is written as U+FFFD.
void AppendJsonString(std::string& out, std::string_view text) {
  out.push_back('"');
  for (std::size_t at = 0; at < text.size(); ++at) {
    const char c = text[at];
    const auto byte = static_cast<unsigned char>(c);
    if (byte >= 0x80U) {
      const std::size_t length = internal_metering_utf8::SequenceLength(byte);
      if (length == 0 ||
          !internal_metering_utf8::WellFormedSequence(text, at, length)) {
        out += "\xEF\xBF\xBD";
      } else {
        out.append(text.substr(at, length));
        at += length - 1;
      }
      continue;
    }
    switch (c) {
      case '"':
        out += R"(\")";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      default:
        if (byte < 0x20U) {
          char buffer[8];
          static_cast<void>(
              std::snprintf(buffer, sizeof(buffer), "\\u%04x", byte));
          out += buffer;
        } else {
          out.push_back(c);
        }
    }
  }
  out.push_back('"');
}

// Appends a finite `value` with two digits after the point, independent of
// the locale (std::to_chars).
void AppendFixed(std::string& out, double value) {
  // The longest fixed form of a finite double: 309 digits, a sign, a point
  // and two decimals.
  std::array<char, 400> buffer{};
  const std::to_chars_result written =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                    std::chars_format::fixed, 2);
  out.append(buffer.data(), written.ptr);
}

bool FiniteSummary(const SampleSummary& summary) noexcept {
  return std::isfinite(summary.min_ns) && std::isfinite(summary.median_ns) &&
         std::isfinite(summary.mad_ns) && std::isfinite(summary.max_ns);
}

std::string Qualified(const BenchmarkCase& benchmark) {
  std::string name(benchmark.family());
  name.push_back('.');
  name.append(benchmark.name());
  return name;
}

Status Failure(std::string_view what) { return Status(ErrorCode::kIo, what); }

// Writes `line` and a newline to `out`.
Status WriteLine(std::FILE* out, const std::string& line) noexcept {
  if (std::fputs(line.c_str(), out) < 0 || std::fputc('\n', out) == EOF) {
    return Failure("benchmark: cannot write the output");
  }
  return Status::Ok();
}

// Flushes `out`; a buffered write that fails shows here.
Status Flush(std::FILE* out) noexcept {
  if (std::fflush(out) != 0 || std::ferror(out) != 0) {
    return Failure("benchmark: cannot write the output");
  }
  return Status::Ok();
}

// Whether two output paths have the same final file name, or one final name
// is the other's followed by ".partial", whatever their directories. The
// comparison is lexical: it reads no file system, so it cannot fail.
bool Conflicting(const std::string& a, const std::string& b) {
  const std::string x = std::filesystem::path(a).filename().native();
  const std::string y = std::filesystem::path(b).filename().native();
  return x == y || x == y + ".partial" || y == x + ".partial";
}

std::string CaseLine(const BenchmarkResult& result) {
  std::string line;
  if (result.check.ok()) {
    line = "ok " + result.family + "." + result.name + " " + result.problem +
           " reps=" + std::to_string(result.samples.size()) + " min_ns=";
    AppendFixed(line, result.summary.min_ns);
    line += " median_ns=";
    AppendFixed(line, result.summary.median_ns);
    line += " mad_ns=";
    AppendFixed(line, result.summary.mad_ns);
    line += " max_ns=";
    AppendFixed(line, result.summary.max_ns);
  } else {
    line = "FAILED " + result.family + "." + result.name + " " +
           result.problem + ": ";
    line.append(result.check.message());
  }
  return line;
}

// Runs `count` timed or untimed runs; appends the durations of timed ones.
Status Repeat(BenchmarkCase& benchmark, const Clock& clock, std::int64_t count,
              std::vector<Nanoseconds>* samples) {
  for (std::int64_t k = 0; k < count; ++k) {
    if (samples == nullptr) {
      Status status = benchmark.Run();
      if (!status.ok()) {
        return status;
      }
      continue;
    }
    const Nanoseconds start = clock.Now();
    Status status = benchmark.Run();
    const Nanoseconds stop = clock.Now();
    if (!status.ok()) {
      return status;
    }
    samples->push_back(stop - start);
  }
  return Status::Ok();
}

Status Profiled(Profiler* profiler, std::string_view region, const auto& body) {
  if (profiler == nullptr) {
    return body();
  }
  Status entered = profiler->Enter(region);
  if (!entered.ok()) {
    return entered;
  }
  const Status status = body();
  const Status exited = profiler->Exit(region);
  return status.ok() ? exited : status;
}

BenchmarkResult RunCase(BenchmarkCase& benchmark, const Clock& clock,
                        const BenchmarkOptions& options, Profiler* profiler) {
  BenchmarkResult result;
  result.family = std::string(benchmark.family());
  result.name = std::string(benchmark.name());
  result.warmup = options.warmup;
  result.samples.reserve(static_cast<std::size_t>(options.repetitions));
  result.check = Profiled(profiler, "prepare",
                          [&] { return benchmark.Prepare(options.size); });
  result.problem = benchmark.Problem();
  if (result.check.ok()) {
    result.check = Profiled(profiler, "warmup", [&] {
      return Repeat(benchmark, clock, options.warmup, nullptr);
    });
  }
  if (result.check.ok()) {
    result.check = Profiled(profiler, "measure", [&] {
      return Repeat(benchmark, clock, options.repetitions, &result.samples);
    });
  }
  if (result.check.ok()) {
    result.check =
        Profiled(profiler, "check", [&] { return benchmark.Check(); });
  }
  if (!result.samples.empty()) {
    Result<SampleSummary> summary = SummarizeSamples(result.samples);
    if (summary.ok()) {
      result.summary = summary.value();
    } else if (result.check.ok()) {
      result.check = summary.status();
    }
  }
  return result;
}

// Writes the qualified names of the selected cases, one per line.
Status ListCases(const std::vector<BenchmarkCase*>& selected, std::FILE* out) {
  for (const BenchmarkCase* benchmark : selected) {
    const Status written = WriteLine(out, Qualified(*benchmark));
    if (!written.ok()) {
      return written;
    }
  }
  return Flush(out);
}

// Writes the result file and the trace file that the options ask for.
Status WriteFiles(const std::vector<BenchmarkResult>& results,
                  const BenchmarkOptions& options,
                  const BenchmarkEnvironment& environment,
                  const Profiler& profiler) {
  if (!options.out.empty()) {
    const Result<std::string> text = BenchmarkResultsJson(results, environment);
    if (!text.ok()) {
      return text.status();
    }
    const Status written = WriteFileAtomically(options.out, text.value());
    if (!written.ok()) {
      return written;
    }
  }
  if (!options.trace.empty()) {
    return profiler.WriteTrace(options.trace);
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_metering_benchmark

BenchmarkCase::~BenchmarkCase() = default;

Result<BenchmarkOptions> ParseBenchmarkArguments(
    std::span<const std::string_view> arguments) noexcept {
  using internal_metering_benchmark::BadArgument;
  using internal_metering_benchmark::kMaxCount;
  using internal_metering_benchmark::ParseCount;
  try {
    BenchmarkOptions options;
    std::vector<std::string_view> seen;
    for (const std::string_view argument : arguments) {
      const std::size_t equals = argument.find('=');
      const std::string_view key = argument.substr(0, equals);
      if (std::find(seen.begin(), seen.end(), key) != seen.end()) {
        return BadArgument(argument, "given twice");
      }
      if (key == "--list") {
        if (equals != std::string_view::npos) {
          return BadArgument(argument, "takes no value");
        }
        options.list = true;
        seen.push_back(key);
        continue;
      }
      if (key != "--repetitions" && key != "--warmup" && key != "--filter" &&
          key != "--out" && key != "--trace" && key != "--size") {
        return BadArgument(argument, "unknown");
      }
      if (equals == std::string_view::npos || equals + 1 == argument.size()) {
        return BadArgument(argument, "needs a value after =");
      }
      const std::string_view value = argument.substr(equals + 1);
      if (key == "--repetitions") {
        if (!ParseCount(value, 1, kMaxCount, options.repetitions)) {
          return BadArgument(argument, "is not a count in [1, 1000000]");
        }
      } else if (key == "--warmup") {
        if (!ParseCount(value, 0, kMaxCount, options.warmup)) {
          return BadArgument(argument, "is not a count in [0, 1000000]");
        }
      } else if (key == "--size") {
        if (value == "small") {
          options.size = BenchmarkSize::kSmall;
        } else if (value == "default") {
          options.size = BenchmarkSize::kDefault;
        } else {
          return BadArgument(argument, "is neither small nor default");
        }
      } else if (key == "--filter") {
        options.filter = std::string(value);
      } else if (key == "--out") {
        options.out = std::string(value);
      } else {
        options.trace = std::string(value);
      }
      seen.push_back(key);
    }
    return options;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "benchmark: out of memory");
  }
}

Result<SampleSummary> SummarizeSamples(
    std::span<const Nanoseconds> samples) noexcept {
  if (samples.empty()) {
    return Status(ErrorCode::kInvalidArgument, "benchmark: no sample");
  }
  for (const Nanoseconds sample : samples) {
    if (sample.count() < 0) {
      return Status(ErrorCode::kInvalidArgument, "benchmark: negative sample");
    }
    if (sample.count() >= internal_metering_benchmark::kSampleLimit) {
      return Status(ErrorCode::kOverflow,
                    "benchmark: a sample of 2^50 ns or more");
    }
  }
  try {
    std::vector<double> values;
    values.reserve(samples.size());
    for (const Nanoseconds sample : samples) {
      values.push_back(static_cast<double>(sample.count()));
    }
    std::sort(values.begin(), values.end());
    SampleSummary summary;
    summary.count = static_cast<std::int64_t>(values.size());
    summary.min_ns = values.front();
    summary.max_ns = values.back();
    summary.median_ns = internal_metering_benchmark::SortedMedian(values);
    for (double& value : values) {
      value = value >= summary.median_ns ? value - summary.median_ns
                                         : summary.median_ns - value;
    }
    std::sort(values.begin(), values.end());
    summary.mad_ns = internal_metering_benchmark::SortedMedian(values);
    return summary;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "benchmark: out of memory");
  }
}

Result<BenchmarkResult> RunBenchmark(BenchmarkCase& benchmark,
                                     const Clock& clock,
                                     const BenchmarkOptions& options,
                                     Profiler* profiler) noexcept {
  if (options.repetitions < 1 ||
      options.repetitions > internal_metering_benchmark::kMaxCount ||
      options.warmup < 0 ||
      options.warmup > internal_metering_benchmark::kMaxCount) {
    return Status(ErrorCode::kInvalidArgument,
                  "benchmark: repetitions or warm-up outside their ranges");
  }
  try {
    if (profiler == nullptr || !profiler->enabled()) {
      return internal_metering_benchmark::RunCase(benchmark, clock, options,
                                                  nullptr);
    }
    const std::string region =
        internal_metering_benchmark::Qualified(benchmark);
    const Status entered = profiler->Enter(region);
    if (!entered.ok()) {
      return entered;
    }
    BenchmarkResult result = internal_metering_benchmark::RunCase(
        benchmark, clock, options, profiler);
    const Status exited = profiler->Exit(region);
    if (!exited.ok() && result.check.ok()) {
      result.check = exited;
    }
    return result;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "benchmark: out of memory");
  }
}

Result<std::string> BenchmarkResultsJson(
    std::span<const BenchmarkResult> results,
    const BenchmarkEnvironment& environment) noexcept {
  using internal_metering_benchmark::AppendFixed;
  using internal_metering_benchmark::AppendJsonString;
  try {
    std::string out = R"({"schema":"imce.benchmark/1","environment":{)";
    out += R"("compiler":)";
    AppendJsonString(out, environment.compiler);
    out += R"(,"build_type":)";
    AppendJsonString(out, environment.build_type);
    out += R"(,"flags":)";
    AppendJsonString(out, environment.flags);
    out += R"(},"cases":[)";
    for (std::size_t i = 0; i < results.size(); ++i) {
      const BenchmarkResult& result = results[i];
      if (!internal_metering_benchmark::FiniteSummary(result.summary)) {
        return Status(ErrorCode::kInvalidArgument,
                      "benchmark: a statistic is not finite");
      }
      if (i > 0) {
        out.push_back(',');
      }
      out += R"({"family":)";
      AppendJsonString(out, result.family);
      out += R"(,"name":)";
      AppendJsonString(out, result.name);
      out += R"(,"problem":)";
      AppendJsonString(out, result.problem);
      out += R"(,"warmup":)" + std::to_string(result.warmup);
      out += R"(,"repetitions":)" + std::to_string(result.samples.size());
      out += R"(,"samples_ns":[)";
      for (std::size_t k = 0; k < result.samples.size(); ++k) {
        if (k > 0) {
          out.push_back(',');
        }
        out += std::to_string(result.samples[k].count());
      }
      out += R"(],"min_ns":)";
      AppendFixed(out, result.summary.min_ns);
      out += R"(,"median_ns":)";
      AppendFixed(out, result.summary.median_ns);
      out += R"(,"mad_ns":)";
      AppendFixed(out, result.summary.mad_ns);
      out += R"(,"max_ns":)";
      AppendFixed(out, result.summary.max_ns);
      out += result.check.ok() ? R"(,"check":"pass")" : R"(,"check":"fail")";
      out += R"(,"message":)";
      AppendJsonString(out, result.check.message());
      out.push_back('}');
    }
    out += "]}";
    return out;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "benchmark: out of memory");
  }
}

Status RunBenchmarkSuite(std::span<BenchmarkCase* const> cases,
                         const BenchmarkOptions& options,
                         const BenchmarkEnvironment& environment,
                         const Clock& clock, std::FILE* out) noexcept {
  using internal_metering_benchmark::Qualified;
  using internal_metering_benchmark::WriteLine;
  try {
    std::vector<BenchmarkCase*> selected;
    for (BenchmarkCase* benchmark : cases) {
      if (Qualified(*benchmark).find(options.filter) != std::string::npos) {
        selected.push_back(benchmark);
      }
    }
    if (selected.empty()) {
      return Status(ErrorCode::kInvalidArgument,
                    "benchmark: the filter selects no case");
    }
    if (options.list) {
      return internal_metering_benchmark::ListCases(selected, out);
    }
    if (!options.out.empty() && !options.trace.empty() &&
        internal_metering_benchmark::Conflicting(options.out, options.trace)) {
      return Status(ErrorCode::kInvalidArgument,
                    "benchmark: the result file and the trace file have the "
                    "same file name or one is the other's name with .partial");
    }
    ProfilerOptions profiler_options;
    profiler_options.enabled = !options.trace.empty();
    Result<Profiler> profiler = MakeProfiler(clock, profiler_options);
    if (!profiler.ok()) {
      return profiler.status();
    }
    std::vector<BenchmarkResult> results;
    std::int64_t failed = 0;
    for (BenchmarkCase* benchmark : selected) {
      Result<BenchmarkResult> result =
          RunBenchmark(*benchmark, clock, options, &profiler.value());
      if (!result.ok()) {
        return result.status();
      }
      failed += result->check.ok() ? 0 : 1;
      const Status written =
          WriteLine(out, internal_metering_benchmark::CaseLine(*result));
      if (!written.ok()) {
        return written;
      }
      results.push_back(std::move(result.value()));
    }
    const auto passed = static_cast<std::int64_t>(results.size()) - failed;
    Status summary =
        WriteLine(out, "benchmarks: " + std::to_string(passed) + " passed, " +
                           std::to_string(failed) + " failed");
    if (!summary.ok()) {
      return summary;
    }
    Status flushed = internal_metering_benchmark::Flush(out);
    if (!flushed.ok()) {
      return flushed;
    }
    Status files = internal_metering_benchmark::WriteFiles(
        results, options, environment, profiler.value());
    if (!files.ok()) {
      return files;
    }
    if (failed > 0) {
      return Status(ErrorCode::kNumerical, "benchmark: a case failed");
    }
    return Status::Ok();
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "benchmark: out of memory");
  }
}

}  // namespace imce
