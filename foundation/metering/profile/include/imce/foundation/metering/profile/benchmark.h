// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The harness of the performance benchmarks: command-line options,
 *   warm-up and repetition counting, sample statistics, the suite runner
 *   and the result file.
 *
 * A benchmark is a BenchmarkCase: Prepare() once, Run() `warmup` times
 * untimed and then `repetitions` times, each timed on a Clock from just
 * before to just after the call, and Check() once at the end, which
 * compares the computed result with an independent value. The harness
 * makes no statement about speed: it measures, summarises and writes.
 *
 * Statistics of a sample of durations x_1..x_n (SummarizeSamples):
 *
 * - min and max: the smallest and largest x_i;
 * - median: the middle value of the sorted sample for odd n, the mean of
 *   the two middle values for even n;
 * - MAD: the median of |x_i - median|.
 *
 * For samples in [0, 2^50) ns every statistic is a multiple of 1/4 ns
 * below 2^50 and is computed exactly in double.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_PROFILE_BENCHMARK_H_
#define IMCE_FOUNDATION_METERING_PROFILE_BENCHMARK_H_

#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/profile/profiler.h"

namespace imce {

/**
 * @brief The problem sizes a suite runs.
 * @ingroup imce_foundation
 */
enum class BenchmarkSize : std::uint8_t {
  kSmall,    ///< Small problems: a quick check that every case runs.
  kDefault,  ///< The sizes of the recorded baselines.
};

/**
 * @brief The options of a benchmark suite run.
 * @ingroup imce_foundation
 */
struct BenchmarkOptions {
  /// Timed runs per case, in [1, 1000000].
  std::int64_t repetitions = 5;
  /// Untimed runs per case before the timed ones, in [0, 1000000].
  std::int64_t warmup = 1;
  /// Runs only the cases whose `family.name` contains this text.
  std::string filter;
  /// The result file; empty writes none.
  std::string out;
  /// The trace file of the run (Profiler::WriteTrace); empty writes none.
  std::string trace;
  /// The problem sizes.
  BenchmarkSize size = BenchmarkSize::kDefault;
  /// Lists the cases instead of running them.
  bool list = false;
};

/**
 * @brief Reads the options from command-line arguments.
 *
 * Accepted forms: `--repetitions=N`, `--warmup=N`, `--filter=TEXT`,
 * `--out=PATH`, `--trace=PATH`, `--size=small` or `--size=default`, and
 * `--list`. N is written in decimal digits only, leading zeros allowed.
 * Options left out keep the
 * defaults of BenchmarkOptions.
 * @param[in] arguments The arguments, without the program name.
 * @return The options; kInvalidArgument, with the argument in the
 *   message, for an unknown or repeated option, a missing or empty value,
 *   a value after `--list`, an N that is not decimal digits or is outside
 *   its range, or another size.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<BenchmarkOptions> ParseBenchmarkArguments(
    std::span<const std::string_view> arguments) noexcept;

/**
 * @brief The statistics of a sample of durations, in nanoseconds (see the
 *   file's table).
 * @ingroup imce_foundation
 */
struct SampleSummary {
  /// The number of samples.
  std::int64_t count = 0;
  /// The smallest sample.
  double min_ns = 0.0;
  /// The median.
  double median_ns = 0.0;
  /// The median absolute deviation from the median.
  double mad_ns = 0.0;
  /// The largest sample.
  double max_ns = 0.0;
};

/**
 * @brief The statistics of `samples`.
 * @param[in] samples The durations.
 * @return The summary; kInvalidArgument for no sample or a negative one;
 *   kOverflow for a sample of 2^50 ns or more.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<SampleSummary> SummarizeSamples(
    std::span<const Nanoseconds> samples) noexcept;

/**
 * @brief One benchmark: a kernel on a fixed problem.
 * @ingroup imce_foundation
 */
class BenchmarkCase {
 public:
  /**
   * @brief Destroys the case.
   * @ingroup imce_foundation
   */
  virtual ~BenchmarkCase();

  /**
   * @brief The kernel family, for example `blas3`.
   * @return The family's name.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual std::string_view family() const noexcept = 0;

  /**
   * @brief The case's name within its family, for example `gemm`.
   * @return The name.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual std::string_view name() const noexcept = 0;

  /**
   * @brief Makes the problem of `size`; called once before every Run.
   * @param[in] size The problem sizes of the run.
   * @return OK, or why the problem cannot be made.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Status Prepare(BenchmarkSize size) noexcept = 0;

  /**
   * @brief A description of the prepared problem, for example `n=256`.
   * @return The description.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual std::string Problem() const = 0;

  /**
   * @brief Runs the kernel once on the prepared problem.
   * @return OK, or the kernel's failure.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Status Run() noexcept = 0;

  /**
   * @brief Compares the result of the last Run with an independent value.
   * @return OK when it agrees; otherwise kNumerical with the difference.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Status Check() noexcept = 0;

 protected:
  /**
   * @brief Constructs the case.
   * @ingroup imce_foundation
   */
  BenchmarkCase() noexcept = default;
  /**
   * @brief Copies the case.
   * @ingroup imce_foundation
   */
  BenchmarkCase(const BenchmarkCase&) = default;
  /**
   * @brief Copies the case.
   * @return This case.
   * @ingroup imce_foundation
   */
  BenchmarkCase& operator=(const BenchmarkCase&) = default;
  /**
   * @brief Moves the case.
   * @ingroup imce_foundation
   */
  BenchmarkCase(BenchmarkCase&&) noexcept = default;
  /**
   * @brief Moves the case.
   * @return This case.
   * @ingroup imce_foundation
   */
  BenchmarkCase& operator=(BenchmarkCase&&) noexcept = default;
};

/**
 * @brief The outcome of one case.
 * @ingroup imce_foundation
 */
struct BenchmarkResult {
  /// The case's family.
  std::string family;
  /// The case's name.
  std::string name;
  /// The case's Problem().
  std::string problem;
  /// Untimed runs.
  std::int64_t warmup = 0;
  /// The timed durations, in run order.
  std::vector<Nanoseconds> samples;
  /// Their statistics.
  SampleSummary summary;
  /// The status of Check(); not OK also when Prepare or a Run failed.
  Status check;
};

/**
 * @brief Runs one case: Prepare, `warmup` untimed runs, `repetitions`
 *   timed runs, Check.
 *
 * With an enabled profiler the case is the region `family.name` with the
 * nested regions `prepare`, `warmup`, `measure` and `check`.
 * @param[in,out] benchmark The case.
 * @param[in] clock The clock of the samples.
 * @param[in] options Repetitions, warm-up and size.
 * @param[in,out] profiler The profiler of the run, or null.
 * @return The result; its `check` holds the first failure of Prepare, a
 *   Run or Check, and `samples` the timed runs done before it.
 *   kInvalidArgument for repetitions or warm-up outside their ranges.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<BenchmarkResult> RunBenchmark(
    BenchmarkCase& benchmark, const Clock& clock,
    const BenchmarkOptions& options, Profiler* profiler) noexcept;

/**
 * @brief The build a suite runs in, written into the result file.
 * @ingroup imce_foundation
 */
struct BenchmarkEnvironment {
  /// The compiler and its version.
  std::string compiler;
  /// The CMake build type.
  std::string build_type;
  /// The compiler flags.
  std::string flags;
};

/**
 * @brief The result file of a suite run.
 *
 * Schema `imce.benchmark/1`: `{"schema":"imce.benchmark/1",
 * "environment":{"compiler":S,"build_type":S,"flags":S},
 * "cases":[{"family":S,"name":S,"problem":S,"warmup":N,"repetitions":N,
 * "samples_ns":[N,...],"min_ns":D,"median_ns":D,"mad_ns":D,"max_ns":D,
 * "check":"pass"|"fail","message":S}]}`, where S is a JSON string (`"`,
 * `\` and the control characters escaped, `\u00XX` for those without a
 * short escape, a byte that does not begin a well-formed UTF-8 sequence as
 * U+FFFD), N a decimal integer and D a decimal with two digits after the
 * point written independently of the locale (exact for the statistics of
 * SummarizeSamples).
 * @param[in] results The cases' results.
 * @param[in] environment The build.
 * @return The JSON text; kInvalidArgument when a statistic is not finite;
 *   kAllocation when memory for it cannot be had.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> BenchmarkResultsJson(
    std::span<const BenchmarkResult> results,
    const BenchmarkEnvironment& environment) noexcept;

/**
 * @brief Runs a suite as its command line asks.
 *
 * With `list`, writes `family.name` of every selected case, one per line.
 * Otherwise runs every selected case in the given order and writes one
 * line per case: `ok family.name problem reps=R min_ns=D median_ns=D
 * mad_ns=D max_ns=D`, or `FAILED family.name problem: message`; then the
 * line `benchmarks: P passed, F failed`. Writes the result file and the
 * trace when the options name them. The lines are flushed before the call
 * returns OK. Warm-up runs do not read the clock.
 * @param[in] cases The cases of the suite.
 * @param[in] options The options.
 * @param[in] environment The build.
 * @param[in] clock The clock of the samples and of the trace.
 * @param[in,out] out Where the lines go.
 * @return OK when every selected case passed; kNumerical when one failed;
 *   kInvalidArgument, before any case runs, when the filter selects no
 *   case or when the result and trace files have the same final file name
 *   or one final name is the other's followed by `.partial`, whatever their
 *   directories (a lexical comparison that reads no file system, so it
 *   also refuses distinct files in different directories); kIo when a line, its
 * flush or a file cannot be written; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status RunBenchmarkSuite(std::span<BenchmarkCase* const> cases,
                                       const BenchmarkOptions& options,
                                       const BenchmarkEnvironment& environment,
                                       const Clock& clock,
                                       std::FILE* out) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_PROFILE_BENCHMARK_H_
