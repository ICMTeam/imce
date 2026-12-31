// SPDX-License-Identifier: Apache-2.0
// The benchmark harness (CTX-F-PERF A1): options, statistics, repetition and
// warm-up counting, the result file and the suite runner, on a ManualClock
// that scripted cases advance, so every sample and statistic is written by
// hand.
#include "imce/foundation/metering/profile/benchmark.h"

#include <gtest/gtest.h>
// newlocale and uselocale are POSIX, declared in <locale.h> only.
#include <locale.h>  // NOLINT(modernize-deprecated-headers)
#include <unistd.h>

#include <array>
#include <clocale>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/profile/profiler.h"

namespace imce {
namespace {

Result<BenchmarkOptions> Parse(std::vector<std::string_view> arguments) {
  return ParseBenchmarkArguments(arguments);
}

TEST(BenchmarkOptions, DefaultsAndEveryOption) {
  const Result<BenchmarkOptions> defaults = Parse({});
  ASSERT_TRUE(defaults.ok());
  EXPECT_EQ(defaults->repetitions, 5);
  EXPECT_EQ(defaults->warmup, 1);
  EXPECT_EQ(defaults->filter, "");
  EXPECT_EQ(defaults->out, "");
  EXPECT_EQ(defaults->trace, "");
  EXPECT_EQ(defaults->size, BenchmarkSize::kDefault);
  EXPECT_FALSE(defaults->list);

  const Result<BenchmarkOptions> all =
      Parse({"--repetitions=1000000", "--warmup=0", "--filter=blas3.",
             "--out=r=1.json", "--trace=t.json", "--size=small", "--list"});
  ASSERT_TRUE(all.ok()) << all.status().message();
  EXPECT_EQ(all->repetitions, 1000000);
  EXPECT_EQ(all->warmup, 0);
  EXPECT_EQ(all->filter, "blas3.");
  EXPECT_EQ(all->out, "r=1.json");
  EXPECT_EQ(all->trace, "t.json");
  EXPECT_EQ(all->size, BenchmarkSize::kSmall);
  EXPECT_TRUE(all->list);

  const Result<BenchmarkOptions> edges =
      Parse({"--repetitions=1", "--warmup=1000000", "--size=default"});
  ASSERT_TRUE(edges.ok());
  EXPECT_EQ(edges->repetitions, 1);
  EXPECT_EQ(edges->warmup, 1000000);
  EXPECT_EQ(edges->size, BenchmarkSize::kDefault);
  const Result<BenchmarkOptions> leading = Parse({"--repetitions=007"});
  ASSERT_TRUE(leading.ok());
  EXPECT_EQ(leading->repetitions, 7);
  // Leading zeros do not count against the range.
  const Result<BenchmarkOptions> zeros =
      Parse({"--repetitions=00000000000000000000001000000",
             "--warmup=0000000000000000000000000"});
  ASSERT_TRUE(zeros.ok()) << zeros.status().message();
  EXPECT_EQ(zeros->repetitions, 1000000);
  EXPECT_EQ(zeros->warmup, 0);
}

TEST(BenchmarkOptions, EveryRefusalNamesItsArgument) {
  const std::vector<std::vector<std::string_view>> refused = {
      {"--foo=1"},
      {"--repetitions_x=1"},
      {"repetitions=5"},
      {"--repetitions"},
      {"--repetitions="},
      {"--repetitions=0"},
      {"--repetitions=1000001"},
      {"--repetitions=-1"},
      {"--repetitions=+5"},
      {"--repetitions=1e3"},
      {"--repetitions= 5"},
      {"--repetitions=12345678"},
      {"--repetitions=000000001000001"},
      {"--warmup=99999999999999999999999999"},
      {"--warmup=-1"},
      {"--warmup=1000001"},
      {"--size=large"},
      {"--size=Small"},
      {"--filter="},
      {"--out"},
      {"--list=1"},
      {"--filter=a", "--filter=b"},
      {"--list", "--list"},
      {"--size=small", "--size=default"},
  };
  for (const std::vector<std::string_view>& arguments : refused) {
    const Result<BenchmarkOptions> parsed = Parse(arguments);
    ASSERT_FALSE(parsed.ok()) << arguments.back();
    EXPECT_EQ(parsed.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_NE(parsed.status().message().find(arguments.back()),
              std::string_view::npos)
        << parsed.status().message();
  }
}

struct SummaryCase {
  std::vector<std::int64_t> samples;
  double min;
  double median;
  double mad;
  double max;
};

TEST(SummarizeSamples, StatisticsAreExact) {
  constexpr std::int64_t kTop = (std::int64_t{1} << 50) - 1;
  // Hand-computed from the definitions in benchmark.h.
  const std::vector<SummaryCase> cases = {
      {{5}, 5, 5, 0, 5},
      {{3, 1, 2}, 1, 2, 1, 3},         // deviations 1, 1, 0
      {{1, 2, 3, 4}, 1, 2.5, 1, 4},    // deviations 1.5, 0.5, 0.5, 1.5
      {{1, 1, 1, 10}, 1, 1, 0, 10},    // deviations 0, 0, 0, 9
      {{0, 0, 1, 2}, 0, 0.5, 0.5, 2},  // deviations 0.5, 0.5, 0.5, 1.5
      {{7, 7}, 7, 7, 0, 7},
      {{10, 0}, 0, 5, 5, 10},
      // median kTop / 2; deviations kTop / 2 - 1 (twice) and kTop / 2
      // (twice), so the MAD is kTop / 2 - 1 / 2.
      {{0, 1, kTop - 1, kTop},
       0,
       0.5 * static_cast<double>(kTop),
       (0.5 * static_cast<double>(kTop)) - 0.5,
       static_cast<double>(kTop)},
  };
  for (const SummaryCase& row : cases) {
    std::vector<Nanoseconds> samples;
    samples.reserve(row.samples.size());
    for (const std::int64_t value : row.samples) {
      samples.emplace_back(value);
    }
    const Result<SampleSummary> summary = SummarizeSamples(samples);
    ASSERT_TRUE(summary.ok());
    EXPECT_EQ(summary->count, static_cast<std::int64_t>(samples.size()));
    EXPECT_EQ(summary->min_ns, row.min);
    EXPECT_EQ(summary->median_ns, row.median);
    EXPECT_EQ(summary->mad_ns, row.mad);
    EXPECT_EQ(summary->max_ns, row.max);
  }
}

TEST(SummarizeSamples, RefusesNoSampleNegativeAndTooLargeSamples) {
  EXPECT_EQ(SummarizeSamples({}).status().code(), ErrorCode::kInvalidArgument);
  const std::array<Nanoseconds, 2> negative = {Nanoseconds(1), Nanoseconds(-1)};
  EXPECT_EQ(SummarizeSamples(negative).status().code(),
            ErrorCode::kInvalidArgument);
  const std::array<Nanoseconds, 2> large = {Nanoseconds(1),
                                            Nanoseconds(std::int64_t{1} << 50)};
  EXPECT_EQ(SummarizeSamples(large).status().code(), ErrorCode::kOverflow);
}

// A case whose k-th Run advances the clock by durations[k], and which
// records the order of the calls.
class ScriptedCase final : public BenchmarkCase {
 public:
  ScriptedCase(ManualClock& clock, std::vector<std::int64_t> durations)
      : clock_(&clock), durations_(std::move(durations)) {}

  [[nodiscard]] std::string_view family() const noexcept override {
    return family_;
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return name_;
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    calls_ += size == BenchmarkSize::kSmall ? "p" : "P";
    return prepare_;
  }
  [[nodiscard]] std::string Problem() const override { return "n=4"; }
  [[nodiscard]] Status Run() noexcept override {
    const std::size_t k = runs_++;
    calls_ += "r";
    if (k == fail_run_) {
      return Status(ErrorCode::kNumerical, "run failed");
    }
    const std::int64_t step = k < durations_.size() ? durations_[k] : 0;
    return clock_->Advance(Nanoseconds(step));
  }
  [[nodiscard]] Status Check() noexcept override {
    calls_ += "c";
    return check_;
  }

  std::string family_ = "fam";
  std::string name_ = "case";
  Status prepare_;
  Status check_;
  std::size_t fail_run_ = 1000;
  std::string calls_;

 private:
  ManualClock* clock_;
  std::vector<std::int64_t> durations_;
  std::size_t runs_ = 0;
};

BenchmarkOptions Options(std::int64_t warmup, std::int64_t repetitions) {
  BenchmarkOptions options;
  options.warmup = warmup;
  options.repetitions = repetitions;
  return options;
}

TEST(RunBenchmark, CountsWarmupAndRepetitionsAndTimesOnlyTheRepetitions) {
  ManualClock clock;
  ScriptedCase scripted(clock, {1000, 2000, 30, 10, 20});
  const Result<BenchmarkResult> result =
      RunBenchmark(scripted, clock, Options(2, 3), nullptr);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(scripted.calls_, "Prrrrrc");
  EXPECT_TRUE(result->check.ok());
  EXPECT_EQ(result->family, "fam");
  EXPECT_EQ(result->name, "case");
  EXPECT_EQ(result->problem, "n=4");
  EXPECT_EQ(result->warmup, 2);
  EXPECT_EQ(result->samples,
            (std::vector<Nanoseconds>{Nanoseconds(30), Nanoseconds(10),
                                      Nanoseconds(20)}));
  EXPECT_EQ(result->summary.count, 3);
  EXPECT_EQ(result->summary.min_ns, 10.0);
  EXPECT_EQ(result->summary.median_ns, 20.0);
  EXPECT_EQ(result->summary.mad_ns, 10.0);  // deviations 10, 10, 0
  EXPECT_EQ(result->summary.max_ns, 30.0);
}

// A clock that counts its readings; the time is the manual clock's.
class CountingClock final : public Clock {
 public:
  explicit CountingClock(const ManualClock& time) : time_(&time) {}
  [[nodiscard]] Nanoseconds Now() const noexcept override {
    ++readings_;
    return time_->Now();
  }
  [[nodiscard]] std::int64_t readings() const { return readings_; }

 private:
  const ManualClock* time_;
  mutable std::int64_t readings_ = 0;
};

TEST(RunBenchmark, WarmupRunsDoNotReadTheClock) {
  ManualClock time;
  const CountingClock clock(time);
  ScriptedCase scripted(time, {1000, 2000, 30, 10, 20});
  const Result<BenchmarkResult> result =
      RunBenchmark(scripted, clock, Options(2, 3), nullptr);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(scripted.calls_, "Prrrrrc");
  // Two readings around each of the three timed runs, none for warm-up.
  EXPECT_EQ(clock.readings(), 6);
}

TEST(RunBenchmark, FailuresStopTheCaseAndAreKept) {
  ManualClock clock;
  {
    ScriptedCase scripted(clock, {});
    scripted.prepare_ = Status(ErrorCode::kAllocation, "no memory");
    const Result<BenchmarkResult> result =
        RunBenchmark(scripted, clock, Options(1, 3), nullptr);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(scripted.calls_, "P");
    EXPECT_EQ(result->check.code(), ErrorCode::kAllocation);
    EXPECT_TRUE(result->samples.empty());
  }
  {
    ScriptedCase scripted(clock, {5, 6, 7, 8});
    scripted.fail_run_ = 3;  // the third timed run
    const Result<BenchmarkResult> result =
        RunBenchmark(scripted, clock, Options(1, 5), nullptr);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(scripted.calls_, "Prrrr");
    EXPECT_EQ(result->check.code(), ErrorCode::kNumerical);
    EXPECT_EQ(result->samples,
              (std::vector<Nanoseconds>{Nanoseconds(6), Nanoseconds(7)}));
    EXPECT_EQ(result->summary.median_ns, 6.5);
  }
  {
    ScriptedCase scripted(clock, {5});
    scripted.check_ = Status(ErrorCode::kNumerical, "differs by 1");
    const Result<BenchmarkResult> result =
        RunBenchmark(scripted, clock, Options(0, 1), nullptr);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(scripted.calls_, "Prc");
    EXPECT_EQ(result->check.code(), ErrorCode::kNumerical);
    EXPECT_EQ(result->check.message(), "differs by 1");
    EXPECT_EQ(result->samples, std::vector<Nanoseconds>{Nanoseconds(5)});
  }
}

TEST(RunBenchmark, RefusesCountsOutsideTheirRanges) {
  ManualClock clock;
  const std::vector<std::pair<std::int64_t, std::int64_t>> refused = {
      {0, 0}, {0, 1000001}, {-1, 1}, {1000001, 1}};
  for (const auto& [warmup, repetitions] : refused) {
    ScriptedCase scripted(clock, {});
    const Result<BenchmarkResult> result =
        RunBenchmark(scripted, clock, Options(warmup, repetitions), nullptr);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(scripted.calls_, "");
  }
}

TEST(RunBenchmark, ProfilesThePhasesOfTheCase) {
  ManualClock clock;
  Result<Profiler> profiler = MakeProfiler(clock, ProfilerOptions{});
  ASSERT_TRUE(profiler.ok());
  ScriptedCase scripted(clock, {4, 5, 6});
  const Result<BenchmarkResult> result =
      RunBenchmark(scripted, clock, Options(1, 2), &profiler.value());
  ASSERT_TRUE(result.ok());
  const Result<ProfileReport> report = profiler->Report();
  ASSERT_TRUE(report.ok());
  ASSERT_EQ(report->threads.size(), 1U);
  const std::vector<RegionStats>& regions = report->threads[0].regions;
  ASSERT_EQ(regions.size(), 5U);
  const std::vector<std::vector<std::string>> paths = {{"fam.case"},
                                                       {"fam.case", "prepare"},
                                                       {"fam.case", "warmup"},
                                                       {"fam.case", "measure"},
                                                       {"fam.case", "check"}};
  const std::vector<std::int64_t> totals = {15, 0, 4, 11, 0};
  for (std::size_t k = 0; k < regions.size(); ++k) {
    EXPECT_EQ(regions[k].path, paths[k]);
    EXPECT_EQ(regions[k].calls, 1);
    EXPECT_EQ(regions[k].total.count(), totals[k]);
  }
  EXPECT_EQ(regions[0].self.count(), 0);
}

TEST(BenchmarkResultsJson, IsTheExactSchemaText) {
  BenchmarkResult first;
  first.family = "blas3";
  first.name = "gemm";
  first.problem = "n=2";
  first.warmup = 1;
  first.samples = {Nanoseconds(3), Nanoseconds(1)};
  first.summary = SampleSummary{2, 1.0, 2.0, 1.0, 3.0};
  BenchmarkResult second;
  second.family = "f\"q";
  second.name = "n\\b";
  second.problem = "x\ny\x01";
  second.check = Status(ErrorCode::kNumerical, "off by\t1");
  const std::array<BenchmarkResult, 2> results = {first, second};
  const BenchmarkEnvironment environment{"gcc 15.2.0", "Release", "-O2"};
  const Result<std::string> json = BenchmarkResultsJson(results, environment);
  ASSERT_TRUE(json.ok());
  EXPECT_EQ(*json,
            "{\"schema\":\"imce.benchmark/1\",\"environment\":{"
            "\"compiler\":\"gcc 15.2.0\",\"build_type\":\"Release\","
            "\"flags\":\"-O2\"},\"cases\":["
            "{\"family\":\"blas3\",\"name\":\"gemm\",\"problem\":\"n=2\","
            "\"warmup\":1,\"repetitions\":2,\"samples_ns\":[3,1],"
            "\"min_ns\":1.00,\"median_ns\":2.00,\"mad_ns\":1.00,"
            "\"max_ns\":3.00,\"check\":\"pass\",\"message\":\"\"},"
            "{\"family\":\"f\\\"q\",\"name\":\"n\\\\b\",\"problem\":"
            "\"x\\ny\\u0001\",\"warmup\":0,\"repetitions\":0,"
            "\"samples_ns\":[],\"min_ns\":0.00,\"median_ns\":0.00,"
            "\"mad_ns\":0.00,\"max_ns\":0.00,\"check\":\"fail\","
            "\"message\":\"off by\\t1\"}]}");
}

TEST(BenchmarkResultsJson, WritesQuarterNanosecondsExactly) {
  BenchmarkResult result;
  result.summary = SampleSummary{1, 0.25, 0.5, 0.75, 1125899906842623.0};
  const std::array<BenchmarkResult, 1> results = {result};
  const Result<std::string> json =
      BenchmarkResultsJson(results, BenchmarkEnvironment{});
  ASSERT_TRUE(json.ok());
  EXPECT_NE(json->find("\"min_ns\":0.25,\"median_ns\":0.50,\"mad_ns\":0.75,"
                       "\"max_ns\":1125899906842623.00"),
            std::string::npos)
      << *json;
}

TEST(BenchmarkResultsJson, WritesLargeFiniteValuesInFullAndRefusesOthers) {
  BenchmarkResult result;
  result.summary = SampleSummary{1, 0.0, 1e100, 0.0, 0.0};
  std::array<BenchmarkResult, 1> results = {result};
  const Result<std::string> json =
      BenchmarkResultsJson(results, BenchmarkEnvironment{});
  ASSERT_TRUE(json.ok());
  // The decimal digits of the double nearest 1e100 (Python: '%.2f' % 1e100).
  EXPECT_NE(json->find("\"median_ns\":10000000000000000159028911097599180468"
                       "360808563945281389781327557747838772170381060813469"
                       "985856815104.00,"),
            std::string::npos)
      << *json;
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity()}) {
    results[0].summary.mad_ns = bad;
    EXPECT_EQ(
        BenchmarkResultsJson(results, BenchmarkEnvironment{}).status().code(),
        ErrorCode::kInvalidArgument);
  }
}

TEST(BenchmarkResultsJson, ReplacesInvalidUtf8) {
  BenchmarkResult result;
  result.family =
      "a\xFF"
      "b";
  result.name = "\xC3\xA9\xE2\x82";
  result.problem = "\xF0\x9F\x98\x80";
  const std::array<BenchmarkResult, 1> results = {result};
  const Result<std::string> json =
      BenchmarkResultsJson(results, BenchmarkEnvironment{"\xC0\xAF", "", ""});
  ASSERT_TRUE(json.ok());
  // U+FFFD is EF BF BD; a truncated sequence gives one per byte.
  EXPECT_NE(json->find("\"compiler\":\"\xEF\xBF\xBD\xEF\xBF\xBD\""),
            std::string::npos)
      << *json;
  EXPECT_NE(json->find("\"family\":\"a\xEF\xBF\xBD"
                       "b\",\"name\":\"\xC3\xA9"
                       "\xEF\xBF\xBD\xEF\xBF\xBD\",\"problem\":\"\xF0\x9F\x98"
                       "\x80\""),
            std::string::npos)
      << *json;
}

TEST(BenchmarkResultsJson, IgnoresTheNumericLocale) {
  // Set by the test's CMake from the locales it builds (as foundation.io).
  // No thread runs yet that could change the environment.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char* name = std::getenv("IMCE_PROFILE_TEST_LOCALE");
  if (name == nullptr || *name == '\0') {
    GTEST_SKIP() << "no test locale was built (IMCE_PROFILE_TEST_LOCALE)";
  }
  using LocaleHandle = decltype(uselocale(nullptr));
  const LocaleHandle locale = newlocale(LC_NUMERIC_MASK, name, nullptr);
  ASSERT_NE(locale, nullptr) << name;
  const LocaleHandle previous = uselocale(locale);
  // Only this thread's locale changes.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  EXPECT_STREQ(localeconv()->decimal_point, ",") << name;
  BenchmarkResult result;
  result.summary = SampleSummary{2, 2.0, 2.5, 0.5, 3.0};
  const std::array<BenchmarkResult, 1> results = {result};
  const Result<std::string> json =
      BenchmarkResultsJson(results, BenchmarkEnvironment{});
  uselocale(previous);
  freelocale(locale);
  ASSERT_TRUE(json.ok());
  EXPECT_NE(json->find("\"min_ns\":2.00,\"median_ns\":2.50,\"mad_ns\":0.50,"
                       "\"max_ns\":3.00,"),
            std::string::npos)
      << *json;
}

class Suite : public ::testing::Test {
 protected:
  void SetUp() override {
    directory_ = std::filesystem::path(::testing::TempDir()) /
                 ("imce_benchmark_" + std::to_string(::getpid()));
    std::filesystem::remove_all(directory_);
    ASSERT_TRUE(std::filesystem::create_directories(directory_));
    out_ = std::tmpfile();
    ASSERT_NE(out_, nullptr);
  }
  void TearDown() override {
    if (out_ != nullptr) {
      static_cast<void>(std::fclose(out_));
    }
    std::filesystem::remove_all(directory_);
  }
  // What the suite wrote to out_.
  std::string Written() {
    std::string text;
    if (std::fseek(out_, 0, SEEK_SET) != 0) {
      return "(cannot rewind)";
    }
    char buffer[4096];
    std::size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), out_)) > 0) {
      text.append(buffer, read);
    }
    return text;
  }
  static std::string Read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()};
  }

  std::filesystem::path directory_;
  std::FILE* out_ = nullptr;
  BenchmarkEnvironment environment_{"cc 1", "Debug", ""};
};

TEST_F(Suite, RunsTheSelectedCasesAndWritesLinesAndFiles) {
  ManualClock clock;
  ScriptedCase a(clock, {100, 10, 30, 20});
  a.family_ = "blas1";
  a.name_ = "dot";
  ScriptedCase b(clock, {});
  b.family_ = "fft";
  b.name_ = "c2c";
  ScriptedCase c(clock, {7, 8});
  c.family_ = "blas3";
  c.name_ = "gemm";
  const std::array<BenchmarkCase*, 3> cases = {&a, &b, &c};
  BenchmarkOptions options = Options(1, 3);
  options.filter = "blas";
  options.size = BenchmarkSize::kSmall;
  options.out = (directory_ / "result.json").string();
  options.trace = (directory_ / "trace.json").string();
  ASSERT_TRUE(
      RunBenchmarkSuite(cases, options, environment_, clock, out_).ok());
  EXPECT_EQ(a.calls_, "prrrrc");
  EXPECT_EQ(b.calls_, "");
  EXPECT_EQ(c.calls_, "prrrrc");
  EXPECT_EQ(Written(),
            "ok blas1.dot n=4 reps=3 min_ns=10.00 median_ns=20.00 "
            "mad_ns=10.00 max_ns=30.00\n"
            "ok blas3.gemm n=4 reps=3 min_ns=0.00 median_ns=0.00 "
            "mad_ns=0.00 max_ns=8.00\n"
            "benchmarks: 2 passed, 0 failed\n");
  // The result file and the trace, written by hand from the script.
  EXPECT_EQ(Read(directory_ / "result.json"),
            "{\"schema\":\"imce.benchmark/1\",\"environment\":{\"compiler\":"
            "\"cc 1\",\"build_type\":\"Debug\",\"flags\":\"\"},\"cases\":["
            "{\"family\":\"blas1\",\"name\":\"dot\",\"problem\":\"n=4\","
            "\"warmup\":1,\"repetitions\":3,\"samples_ns\":[10,30,20],"
            "\"min_ns\":10.00,\"median_ns\":20.00,\"mad_ns\":10.00,"
            "\"max_ns\":30.00,\"check\":\"pass\",\"message\":\"\"},"
            "{\"family\":\"blas3\",\"name\":\"gemm\",\"problem\":\"n=4\","
            "\"warmup\":1,\"repetitions\":3,\"samples_ns\":[8,0,0],"
            "\"min_ns\":0.00,\"median_ns\":0.00,\"mad_ns\":0.00,"
            "\"max_ns\":8.00,\"check\":\"pass\",\"message\":\"\"}]}");
  // dot: warm-up [0, 100) ns, measure [100, 160); gemm: warm-up
  // [160, 167), measure [167, 175).
  const std::vector<std::tuple<std::string, char, std::string>> events = {
      {"blas1.dot", 'B', "0.000"},  {"prepare", 'B', "0.000"},
      {"prepare", 'E', "0.000"},    {"warmup", 'B', "0.000"},
      {"warmup", 'E', "0.100"},     {"measure", 'B', "0.100"},
      {"measure", 'E', "0.160"},    {"check", 'B', "0.160"},
      {"check", 'E', "0.160"},      {"blas1.dot", 'E', "0.160"},
      {"blas3.gemm", 'B', "0.160"}, {"prepare", 'B', "0.160"},
      {"prepare", 'E', "0.160"},    {"warmup", 'B', "0.160"},
      {"warmup", 'E', "0.167"},     {"measure", 'B', "0.167"},
      {"measure", 'E', "0.175"},    {"check", 'B', "0.175"},
      {"check", 'E', "0.175"},      {"blas3.gemm", 'E', "0.175"}};
  std::string trace = R"({"traceEvents":[)";
  for (std::size_t k = 0; k < events.size(); ++k) {
    const auto& [name, phase, ts] = events[k];
    trace.append(k > 0 ? "," : "")
        .append(R"({"name":")")
        .append(name)
        .append(R"(","ph":")")
        .push_back(phase);
    trace.append(R"(","ts":)").append(ts).append(R"(,"pid":1,"tid":0})");
  }
  trace += R"(],"displayTimeUnit":"ns","otherData":{"dropped_events":0}})";
  EXPECT_EQ(Read(directory_ / "trace.json"), trace);
}

TEST_F(Suite, ListsTheSelectedCases) {
  ManualClock clock;
  ScriptedCase a(clock, {});
  ScriptedCase b(clock, {});
  b.name_ = "other";
  const std::array<BenchmarkCase*, 2> cases = {&a, &b};
  BenchmarkOptions options;
  options.list = true;
  ASSERT_TRUE(
      RunBenchmarkSuite(cases, options, environment_, clock, out_).ok());
  EXPECT_EQ(Written(), "fam.case\nfam.other\n");
  EXPECT_EQ(a.calls_, "");
}

TEST_F(Suite, AFailedCaseIsReportedAndTheOthersRun) {
  ManualClock clock;
  ScriptedCase a(clock, {3});
  a.check_ = Status(ErrorCode::kNumerical, "off by 2");
  ScriptedCase b(clock, {4});
  b.name_ = "next";
  const std::array<BenchmarkCase*, 2> cases = {&a, &b};
  const Status status =
      RunBenchmarkSuite(cases, Options(0, 1), environment_, clock, out_);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(Written(),
            "FAILED fam.case n=4: off by 2\n"
            "ok fam.next n=4 reps=1 min_ns=4.00 median_ns=4.00 mad_ns=0.00 "
            "max_ns=4.00\n"
            "benchmarks: 1 passed, 1 failed\n");
}

TEST_F(Suite, RefusalsAreNamed) {
  ManualClock clock;
  ScriptedCase a(clock, {});
  const std::array<BenchmarkCase*, 1> cases = {&a};
  BenchmarkOptions options;
  options.filter = "nothing";
  EXPECT_EQ(RunBenchmarkSuite(cases, options, environment_, clock, out_).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Written(), "");
  // The result file cannot be created.
  options = Options(0, 1);
  options.out = (directory_ / "missing" / "result.json").string();
  EXPECT_EQ(RunBenchmarkSuite(cases, options, environment_, clock, out_).code(),
            ErrorCode::kIo);
  // The lines cannot be written.
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> read_only(
      std::fopen("/dev/null", "r"), &std::fclose);
  ASSERT_NE(read_only, nullptr);
  EXPECT_EQ(RunBenchmarkSuite(cases, Options(0, 1), environment_, clock,
                              read_only.get())
                .code(),
            ErrorCode::kIo);
  EXPECT_TRUE(std::filesystem::is_empty(directory_));
}

TEST_F(Suite, ConflictingOutputsAreRefusedBeforeAnyCaseRuns) {
  ManualClock clock;
  ScriptedCase a(clock, {1});
  const std::array<BenchmarkCase*, 1> cases = {&a};
  const std::string d = directory_.string();
  // A link to the directory: d/alias/x is d/x.
  std::filesystem::create_directory_symlink(directory_, directory_ / "alias");
  // Pairs whose final file names are equal or differ by ".partial",
  // whatever their directories: relative, through "." and "..", through a
  // link, and distinct files in different directories (refused too).
  const std::vector<std::pair<std::string, std::string>> conflicts = {
      {d + "/x", d + "/x"},
      {d + "/x.partial", d + "/x"},
      {d + "/x", d + "/x.partial"},
      {d + "/./x", d + "/x"},
      {d + "/sub/../x", d + "/x"},
      {"x", "./x"},
      {"./x", "x"},
      {"x.partial", "./x"},
      {"./x", "x.partial"},
      {"x", d + "/x"},
      {d + "/alias/x", d + "/x"},
      {d + "/alias/x.partial", d + "/x"},
      {d + "/x", d + "/alias/x.partial"},
      {d + "/one/x", d + "/two/x"}};
  for (const auto& [out, trace] : conflicts) {
    BenchmarkOptions options = Options(0, 1);
    options.out = out;
    options.trace = trace;
    const Status status =
        RunBenchmarkSuite(cases, options, environment_, clock, out_);
    EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument)
        << out << " " << trace;
    EXPECT_EQ(status.message(),
              "benchmark: the result file and the trace file have the same "
              "file name or one is the other's name with .partial")
        << out << " " << trace;
  }
  EXPECT_EQ(a.calls_, "");
  EXPECT_EQ(Written(), "");
  // Nothing was written: the directory holds only the link, and no x or
  // x.partial was created in the working directory.
  std::vector<std::string> entries;
  for (const auto& entry : std::filesystem::directory_iterator(directory_)) {
    entries.push_back(entry.path().filename().string());
  }
  EXPECT_EQ(entries, std::vector<std::string>{"alias"});
  EXPECT_FALSE(std::filesystem::exists(std::filesystem::symlink_status("x")));
  EXPECT_FALSE(
      std::filesystem::exists(std::filesystem::symlink_status("x.partial")));
}

TEST_F(Suite, AnUnresolvableDirectoryIsAnIoFailure) {
  ManualClock clock;
  ScriptedCase a(clock, {1});
  const std::array<BenchmarkCase*, 1> cases = {&a};
  // A link that points to itself: no path below it can be resolved.
  std::filesystem::create_symlink(directory_ / "loop", directory_ / "loop");
  for (const bool out_in_loop : {true, false}) {
    BenchmarkOptions options = Options(0, 1);
    const std::string looped = (directory_ / "loop" / "a.json").string();
    const std::string plain = (directory_ / "b.json").string();
    options.out = out_in_loop ? looped : plain;
    options.trace = out_in_loop ? plain : looped;
    EXPECT_EQ(
        RunBenchmarkSuite(cases, options, environment_, clock, out_).code(),
        ErrorCode::kIo)
        << out_in_loop;
    std::filesystem::remove(directory_ / "b.json");
  }
}

TEST_F(Suite, AFailedFlushIsReported) {
  ManualClock clock;
  ScriptedCase a(clock, {1});
  const std::array<BenchmarkCase*, 1> cases = {&a};
  for (const bool list : {true, false}) {
    // A fully buffered stream on /dev/full: the lines fit in the buffer and
    // fail only when flushed.
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> full(
        std::fopen("/dev/full", "w"), &std::fclose);
    ASSERT_NE(full, nullptr);
    ASSERT_EQ(std::setvbuf(full.get(), nullptr, _IOFBF, 1 << 16), 0);
    BenchmarkOptions options = Options(0, 1);
    options.list = list;
    EXPECT_EQ(RunBenchmarkSuite(cases, options, environment_, clock, full.get())
                  .code(),
              ErrorCode::kIo)
        << list;
  }
}

}  // namespace
}  // namespace imce
