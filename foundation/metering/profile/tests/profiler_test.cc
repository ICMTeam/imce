// SPDX-License-Identifier: Apache-2.0
// The profiler of one request (CTX-F-PERF A1): regions, counters, memory
// readings and the trace on a ManualClock and a scripted memory probe, so
// every expected time, byte count and trace text is written by hand from
// the script.
#include "imce/foundation/metering/profile/profiler.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/execute.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"

// Counts the allocations of the calling thread while `counting` is set, for
// the test that a disabled profiler does not allocate.
namespace {
thread_local bool counting = false;
std::atomic<std::int64_t> allocations{0};
}  // namespace

void* operator new(std::size_t size) {
  if (counting) {
    allocations.fetch_add(1);
  }
  void* memory = std::malloc(size == 0 ? 1 : size);
  if (memory == nullptr) {
    throw std::bad_alloc();
  }
  return memory;
}

void operator delete(void* memory) noexcept { std::free(memory); }

void operator delete(void* memory, std::size_t /*size*/) noexcept {
  std::free(memory);
}

namespace imce {
namespace {

using std::chrono_literals::operator""ns;

static_assert(noexcept(std::declval<Profiler&>().Enter("a")));
static_assert(noexcept(std::declval<Profiler&>().Exit("a")));
static_assert(noexcept(std::declval<Profiler&>().Count("a", 1)));
static_assert(noexcept(std::declval<const Profiler&>().Report()));
static_assert(noexcept(std::declval<const Profiler&>().TraceJson()));

Profiler Make(const Clock& clock, ProfilerOptions options = {}) {
  Result<Profiler> made = MakeProfiler(clock, options);
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

void Advance(ManualClock& clock, std::int64_t nanoseconds) {
  ASSERT_TRUE(clock.Advance(Nanoseconds(nanoseconds)).ok());
}

std::string Optional(const std::optional<std::uint64_t>& value) {
  return value ? std::to_string(*value) : std::string("-");
}

std::string Memory(const MemoryUse& use) {
  return Optional(use.start_bytes) + "/" + Optional(use.end_bytes) + "/" +
         Optional(use.peak_bytes);
}

// Every field of a report, for the comparison of complete states.
std::string Describe(const ProfileReport& report) {
  std::ostringstream out;
  for (const ThreadProfile& thread : report.threads) {
    out << "thread " << thread.index << " open " << thread.open_regions << "\n";
    for (const RegionStats& region : thread.regions) {
      out << " region";
      for (const std::string& name : region.path) {
        out << " " << name;
      }
      out << " calls " << region.calls << " total " << region.total.count()
          << " self " << region.self.count() << " min " << region.min.count()
          << " max " << region.max.count() << " host " << Memory(region.host)
          << " device " << Memory(region.device) << "\n";
    }
    for (const CounterStats& counter : thread.counters) {
      out << " counter " << counter.name << " " << counter.total << "\n";
    }
  }
  out << "host " << Memory(report.host) << " device " << Memory(report.device)
      << " events " << report.trace_events << " dropped "
      << report.dropped_events << "\n";
  return out.str();
}

// The report and the trace: the complete observable state.
std::string State(const Profiler& profiler) {
  const Result<ProfileReport> report = profiler.Report();
  const Result<std::string> trace = profiler.TraceJson();
  EXPECT_TRUE(report.ok());
  EXPECT_TRUE(trace.ok());
  return Describe(*report) + *trace;
}

const RegionStats* Find(const ThreadProfile& thread,
                        const std::vector<std::string>& path) {
  for (const RegionStats& region : thread.regions) {
    if (region.path == path) {
      return &region;
    }
  }
  return nullptr;
}

TEST(Profiler, NestedRegionsHaveExactTimesAndSelfTimes) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  ASSERT_TRUE(profiler.enabled());
  // a [10, 38) holds b [15, 22), b [25, 27) and c [28, 32); then b at the
  // top level [40, 41).
  Advance(clock, 10);
  ASSERT_TRUE(profiler.Enter("a").ok());
  Advance(clock, 5);
  ASSERT_TRUE(profiler.Enter("b").ok());
  Advance(clock, 7);
  ASSERT_TRUE(profiler.Exit("b").ok());
  Advance(clock, 3);
  ASSERT_TRUE(profiler.Enter("b").ok());
  Advance(clock, 2);
  ASSERT_TRUE(profiler.Exit("b").ok());
  Advance(clock, 1);
  ASSERT_TRUE(profiler.Enter("c").ok());
  Advance(clock, 4);
  ASSERT_TRUE(profiler.Exit("c").ok());
  Advance(clock, 6);
  ASSERT_TRUE(profiler.Exit("a").ok());
  Advance(clock, 2);
  ASSERT_TRUE(profiler.Enter("b").ok());
  Advance(clock, 1);
  ASSERT_TRUE(profiler.Exit("b").ok());

  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(Describe(*report),
            "thread 0 open 0\n"
            " region a calls 1 total 28 self 15 min 28 max 28 host -/-/- "
            "device -/-/-\n"
            " region a b calls 2 total 9 self 9 min 2 max 7 host -/-/- "
            "device -/-/-\n"
            " region a c calls 1 total 4 self 4 min 4 max 4 host -/-/- "
            "device -/-/-\n"
            " region b calls 1 total 1 self 1 min 1 max 1 host -/-/- "
            "device -/-/-\n"
            "host -/-/- device -/-/- events 10 dropped 0\n");
  // The self times add up to the time of the top-level regions.
  std::int64_t self = 0;
  for (const RegionStats& region : report->threads[0].regions) {
    self += region.self.count();
  }
  EXPECT_EQ(self, 28 + 1);
}

TEST(Profiler, SelfTimeLeavesOutChildrenOfAnOpenCall) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  ASSERT_TRUE(profiler.Enter("a").ok());
  Advance(clock, 4);
  ASSERT_TRUE(profiler.Exit("a").ok());
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Enter("b").ok());
  Advance(clock, 5);
  ASSERT_TRUE(profiler.Exit("b").ok());
  // a's second call is open: its child's 5 ns are not part of a's 4 ns.
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  const RegionStats* a = Find(report->threads[0], {"a"});
  ASSERT_NE(a, nullptr);
  EXPECT_EQ(a->total, 4ns);
  EXPECT_EQ(a->self, 4ns);
  EXPECT_EQ(report->threads[0].open_regions, 1U);
}

TEST(Profiler, TraceIsTheExactChromeTraceText) {
  ManualClock clock(Nanoseconds(1000));
  Profiler profiler = Make(clock);
  Advance(clock, 5);
  ASSERT_TRUE(profiler.Enter("solve").ok());
  Advance(clock, 1234567);
  ASSERT_TRUE(profiler.Count("iterations", 3).ok());
  ASSERT_TRUE(profiler.Count("iterations", -1).ok());
  Advance(clock, 1000);
  ASSERT_TRUE(profiler.Exit("solve").ok());
  const Result<std::string> trace = profiler.TraceJson();
  ASSERT_TRUE(trace.ok());
  // Times since MakeProfiler (1000 ns): 5, 1234572, 1234572, 1235572 ns.
  EXPECT_EQ(*trace,
            "{\"traceEvents\":["
            "{\"name\":\"solve\",\"ph\":\"B\",\"ts\":0.005,\"pid\":1,"
            "\"tid\":0},"
            "{\"name\":\"iterations\",\"ph\":\"C\",\"ts\":1234.572,\"pid\":1,"
            "\"tid\":0,\"args\":{\"value\":3}},"
            "{\"name\":\"iterations\",\"ph\":\"C\",\"ts\":1234.572,\"pid\":1,"
            "\"tid\":0,\"args\":{\"value\":2}},"
            "{\"name\":\"solve\",\"ph\":\"E\",\"ts\":1235.572,\"pid\":1,"
            "\"tid\":0}"
            "],\"displayTimeUnit\":\"ns\",\"otherData\":{\"dropped_events\":0}"
            "}");
}

TEST(Profiler, TraceEscapesQuotesAndBackslashesAndKeepsUtf8) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  ASSERT_TRUE(profiler.Enter("a\"b\\c \xC3\xA9 \xF0\x9F\x98\x80").ok());
  ASSERT_TRUE(profiler.Exit("a\"b\\c \xC3\xA9 \xF0\x9F\x98\x80").ok());
  const Result<std::string> trace = profiler.TraceJson();
  ASSERT_TRUE(trace.ok());
  EXPECT_EQ(*trace,
            "{\"traceEvents\":["
            "{\"name\":\"a\\\"b\\\\c \xC3\xA9 \xF0\x9F\x98\x80\",\"ph\":\"B\","
            "\"ts\":0.000,\"pid\":1,\"tid\":0},"
            "{\"name\":\"a\\\"b\\\\c \xC3\xA9 \xF0\x9F\x98\x80\",\"ph\":\"E\","
            "\"ts\":0.000,\"pid\":1,\"tid\":0}"
            "],\"displayTimeUnit\":\"ns\",\"otherData\":{\"dropped_events\":0}"
            "}");
}

// The name rule of profiler.h, one row per kind of name.
struct NameCase {
  const char* what;
  std::string name;
  bool accepted;
};

std::vector<NameCase> NameCases() {
  return {
      {"empty", "", false},
      {"257 bytes", std::string(257, 'x'), false},
      {"256 bytes", std::string(256, 'x'), true},
      {"U+0001", std::string("a\x01"), false},
      {"U+0000", std::string("a\0b", 3), false},
      {"newline", "a\nb", false},
      {"U+001F", "\x1F", false},
      {"U+007F", "\x7F", false},
      {"space and punctuation", " !\"#/\\~", true},
      {"two-byte", "\xC3\xA9", true},
      {"three-byte", "\xE6\x97\xA5", true},
      {"largest three-byte", "\xEF\xBF\xBF", true},
      {"four-byte", "\xF0\x9F\x98\x80", true},
      {"largest code point", "\xF4\x8F\xBF\xBF", true},
      {"lone continuation", "\x80", false},
      {"overlong two-byte", "\xC0\xAF", false},
      {"overlong C1", "\xC1\xBF", false},
      {"overlong three-byte", "\xE0\x80\x80", false},
      {"surrogate", "\xED\xA0\x80", false},
      {"overlong four-byte", "\xF0\x80\x80\x80", false},
      {"above U+10FFFF", "\xF4\x90\x80\x80", false},
      {"F5 lead", "\xF5\x80\x80\x80", false},
      {"FF byte", "\xFF", false},
      {"truncated three-byte", "\xE2\x82", false},
      {"bad continuation", "\xE2\x28\xA1", false},
  };
}

TEST(Profiler, NamesFollowTheRuleAndRefusalsChangeNothing) {
  for (const NameCase& row : NameCases()) {
    SCOPED_TRACE(row.what);
    ManualClock clock;
    Profiler profiler = Make(clock);
    ASSERT_TRUE(profiler.Enter("outer").ok());
    ASSERT_TRUE(profiler.Count("n", 1).ok());
    Advance(clock, 3);
    const std::string before = State(profiler);
    const Status entered = profiler.Enter(row.name);
    if (row.accepted) {
      EXPECT_TRUE(entered.ok()) << entered.message();
      EXPECT_TRUE(profiler.Exit(row.name).ok());
      EXPECT_TRUE(profiler.Count(row.name, 1).ok());
      continue;
    }
    EXPECT_EQ(entered.code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(State(profiler), before);
    EXPECT_EQ(profiler.Count(row.name, 1).code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(State(profiler), before);
  }
}

TEST(Profiler, ExitRefusalsChangeNothing) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  const std::string empty = State(profiler);
  EXPECT_EQ(profiler.Exit("a").code(), ErrorCode::kInvalidState);
  EXPECT_EQ(State(profiler), empty);

  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Enter("b").ok());
  Advance(clock, 2);
  const std::string open = State(profiler);
  EXPECT_EQ(profiler.Exit("a").code(), ErrorCode::kInvalidState);
  EXPECT_EQ(State(profiler), open);
  EXPECT_EQ(profiler.Exit("c").code(), ErrorCode::kInvalidState);
  EXPECT_EQ(State(profiler), open);
  ASSERT_TRUE(profiler.Exit("b").ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  const std::string closed = State(profiler);
  EXPECT_EQ(profiler.Exit("a").code(), ErrorCode::kInvalidState);
  EXPECT_EQ(State(profiler), closed);
}

TEST(Profiler, DurationAndTotalOverflowsAreRefusedWithTheRegionOpen) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  // A duration from the smallest to the largest time does not fit.
  {
    ManualClock clock{Nanoseconds(kMin)};
    Profiler profiler = Make(clock);
    ASSERT_TRUE(profiler.Enter("a").ok());
    Advance(clock, kMax);
    Advance(clock, 1);  // now 0: kMin + 2^63 = 0
    // 0 - kMin = 2^63 does not fit.
    const std::string before = State(profiler);
    EXPECT_EQ(profiler.Exit("a").code(), ErrorCode::kOverflow);
    EXPECT_EQ(State(profiler), before);
  }
  // Two calls whose durations add up past the largest int64.
  {
    ManualClock clock{Nanoseconds(kMin)};
    Profiler profiler = Make(clock);
    ASSERT_TRUE(profiler.Enter("a").ok());
    Advance(clock, kMax);
    ASSERT_TRUE(profiler.Exit("a").ok());
    ASSERT_TRUE(profiler.Enter("a").ok());
    Advance(clock, 1);
    const std::string before = State(profiler);
    EXPECT_EQ(profiler.Exit("a").code(), ErrorCode::kOverflow);
    EXPECT_EQ(State(profiler), before);
    const Result<ProfileReport> report = profiler.Report();
    ASSERT_TRUE(report.ok());
    EXPECT_EQ(report->threads[0].open_regions, 1U);
    EXPECT_EQ(report->threads[0].regions[0].total, Nanoseconds(kMax));
  }
  // Two child calls of one open call add up past the largest int64.
  {
    ManualClock clock{Nanoseconds(kMin)};
    Profiler profiler = Make(clock);
    ASSERT_TRUE(profiler.Enter("p").ok());
    ASSERT_TRUE(profiler.Enter("x").ok());
    Advance(clock, kMax);
    ASSERT_TRUE(profiler.Exit("x").ok());
    ASSERT_TRUE(profiler.Enter("y").ok());
    Advance(clock, 1);
    const std::string before = State(profiler);
    EXPECT_EQ(profiler.Exit("y").code(), ErrorCode::kOverflow);
    EXPECT_EQ(State(profiler), before);
  }
}

TEST(Profiler, CounterTotalsAndTheirOverflow) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  ManualClock clock;
  Profiler profiler = Make(clock);
  ASSERT_TRUE(profiler.Count("up", kMax - 1).ok());
  ASSERT_TRUE(profiler.Count("up", 1).ok());
  ASSERT_TRUE(profiler.Count("down", kMin).ok());
  ASSERT_TRUE(profiler.Count("zero", 0).ok());
  const std::string before = State(profiler);
  EXPECT_EQ(profiler.Count("up", 1).code(), ErrorCode::kOverflow);
  EXPECT_EQ(State(profiler), before);
  EXPECT_EQ(profiler.Count("down", -1).code(), ErrorCode::kOverflow);
  EXPECT_EQ(State(profiler), before);
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  const std::vector<CounterStats>& counters = report->threads[0].counters;
  ASSERT_EQ(counters.size(), 3U);
  EXPECT_EQ(counters[0].name, "up");
  EXPECT_EQ(counters[0].total, kMax);
  EXPECT_EQ(counters[1].name, "down");
  EXPECT_EQ(counters[1].total, kMin);
  EXPECT_EQ(counters[2].name, "zero");
  EXPECT_EQ(counters[2].total, 0);
}

// Returns scripted readings in call order; an empty entry fails with
// kUnavailable.
class ScriptedProbe final : public MemoryProbe {
 public:
  ScriptedProbe(std::vector<std::optional<std::uint64_t>> host,
                std::vector<std::optional<std::uint64_t>> device)
      : host_(std::move(host)), device_(std::move(device)) {}

  [[nodiscard]] Result<ByteAmount> HostBytes() const noexcept override {
    return Next(host_, host_calls_);
  }
  [[nodiscard]] Result<ByteAmount> DeviceBytes() const noexcept override {
    return Next(device_, device_calls_);
  }
  [[nodiscard]] std::size_t host_calls() const { return host_calls_; }

 private:
  static Result<ByteAmount> Next(
      const std::vector<std::optional<std::uint64_t>>& script,
      std::size_t& calls) noexcept {
    const std::size_t k = calls++;
    const std::optional<std::uint64_t> reading =
        k < script.size() ? script[k] : std::nullopt;
    if (!reading.has_value()) {
      return Status(ErrorCode::kUnavailable, "no reading");
    }
    return ByteAmount::Measured(*reading);
  }

  std::vector<std::optional<std::uint64_t>> host_;
  std::vector<std::optional<std::uint64_t>> device_;
  mutable std::size_t host_calls_ = 0;
  mutable std::size_t device_calls_ = 0;
};

TEST(Profiler, MemoryIsReadAtTheRequestAndRegionBoundaries) {
  // Readings at MakeProfiler, Enter a, Enter b, Exit b, Exit a, Report.
  const ScriptedProbe probe({100, 150, 400, 120, 130, 110},
                            {7, 9, 8, std::nullopt, 5, 6});
  ManualClock clock;
  ProfilerOptions options;
  options.memory = &probe;
  Profiler profiler = Make(clock, options);
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Enter("b").ok());
  ASSERT_TRUE(profiler.Exit("b").ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(probe.host_calls(), 6U);
  EXPECT_EQ(Describe(*report),
            "thread 0 open 0\n"
            " region a calls 1 total 0 self 0 min 0 max 0 host 150/130/400 "
            "device 9/5/9\n"
            " region a b calls 1 total 0 self 0 min 0 max 0 host 400/120/400 "
            "device 8/-/8\n"
            "host 100/110/400 device 7/6/9 events 4 dropped 0\n");
}

TEST(Profiler, UnavailableMemoryIsLeftOut) {
  const ScriptedProbe probe({}, {});
  ManualClock clock;
  ProfilerOptions options;
  options.memory = &probe;
  Profiler profiler = Make(clock, options);
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(Describe(*report),
            "thread 0 open 0\n"
            " region a calls 1 total 0 self 0 min 0 max 0 host -/-/- "
            "device -/-/-\n"
            "host -/-/- device -/-/- events 2 dropped 0\n");
}

TEST(Profiler, SystemProbeReadsTheHostAndAgreesWithTheDeviceMeasurement) {
  const MemoryProbe& probe = SystemMemoryProbe();
  const Result<ByteAmount> host = probe.HostBytes();
  ASSERT_TRUE(host.ok()) << host.status().message();
  EXPECT_TRUE(host->measured());
  EXPECT_GT(host->bytes(), 0U);
  const Result<DeviceMemory> measured = MeasureDeviceMemory();
  const Result<ByteAmount> device = probe.DeviceBytes();
  ASSERT_EQ(device.ok(), measured.ok());
  if (!measured.ok()) {
    EXPECT_EQ(device.status().code(), measured.status().code());
  } else {
    EXPECT_TRUE(device->measured());
  }
}

TEST(Profiler, TraceCapacityKeepsTheTraceBalancedAndCountsDrops) {
  ManualClock clock;
  ProfilerOptions options;
  options.trace_capacity = 5;
  Profiler profiler = Make(clock, options);
  // Kept: B a, B b, C c (5 slots with the two pending E). Dropped: B d,
  // C e, E d. Kept: E b, E a. Dropped: B f, E f.
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Enter("b").ok());
  ASSERT_TRUE(profiler.Count("c", 1).ok());
  ASSERT_TRUE(profiler.Enter("d").ok());
  ASSERT_TRUE(profiler.Count("e", 1).ok());
  ASSERT_TRUE(profiler.Exit("d").ok());
  ASSERT_TRUE(profiler.Exit("b").ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  ASSERT_TRUE(profiler.Enter("f").ok());
  ASSERT_TRUE(profiler.Exit("f").ok());
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(report->trace_events, 5U);
  EXPECT_EQ(report->dropped_events, 5U);
  // Statistics are kept for the calls that were not traced.
  ASSERT_NE(Find(report->threads[0], {"a", "b", "d"}), nullptr);
  EXPECT_EQ(Find(report->threads[0], {"a", "b", "d"})->calls, 1);
  ASSERT_NE(Find(report->threads[0], {"f"}), nullptr);
  EXPECT_EQ(Find(report->threads[0], {"f"})->calls, 1);
  EXPECT_EQ(report->threads[0].counters.size(), 2U);
  const Result<std::string> trace = profiler.TraceJson();
  ASSERT_TRUE(trace.ok());
  EXPECT_EQ(*trace,
            "{\"traceEvents\":["
            "{\"name\":\"a\",\"ph\":\"B\",\"ts\":0.000,\"pid\":1,\"tid\":0},"
            "{\"name\":\"b\",\"ph\":\"B\",\"ts\":0.000,\"pid\":1,\"tid\":0},"
            "{\"name\":\"c\",\"ph\":\"C\",\"ts\":0.000,\"pid\":1,\"tid\":0,"
            "\"args\":{\"value\":1}},"
            "{\"name\":\"b\",\"ph\":\"E\",\"ts\":0.000,\"pid\":1,\"tid\":0},"
            "{\"name\":\"a\",\"ph\":\"E\",\"ts\":0.000,\"pid\":1,\"tid\":0}"
            "],\"displayTimeUnit\":\"ns\",\"otherData\":{\"dropped_events\":5}"
            "}");
}

TEST(Profiler, ZeroCapacityKeepsNoEvent) {
  ManualClock clock;
  ProfilerOptions options;
  options.trace_capacity = 0;
  Profiler profiler = Make(clock, options);
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Count("c", 1).ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(report->trace_events, 0U);
  EXPECT_EQ(report->dropped_events, 3U);
  EXPECT_EQ(report->threads[0].regions[0].calls, 1);
}

TEST(Profiler, AnUnallocatableTraceBufferIsRefused) {
  ManualClock clock;
  ProfilerOptions options;
  options.trace_capacity = std::numeric_limits<std::size_t>::max();
  const Result<Profiler> made = MakeProfiler(clock, options);
  ASSERT_FALSE(made.ok());
  EXPECT_EQ(made.status().code(), ErrorCode::kAllocation);
}

TEST(Profiler, DisabledProfilerRecordsNothingAndDoesNotAllocate) {
  ManualClock clock;
  const ScriptedProbe probe({1}, {1});
  ProfilerOptions options;
  options.enabled = false;
  options.memory = &probe;
  std::int64_t counted = 0;
  {
    allocations.store(0);
    counting = true;
    Result<Profiler> made = MakeProfiler(clock, options);
    bool all_ok = made.ok() && !made->enabled();
    if (made.ok()) {
      Profiler& profiler = made.value();
      all_ok = all_ok && profiler.Enter("a").ok() &&
               profiler.Count("c", 1).ok() && profiler.Exit("a").ok() &&
               profiler.Exit("never entered").ok() && profiler.Enter("").ok();
      {
        const ScopedRegion region(&profiler, "scoped");
        all_ok = all_ok && region.status().ok();
      }
      const ScopedRegion null_region(nullptr, "null");
      all_ok = all_ok && null_region.status().ok();
    }
    counting = false;
    counted = allocations.load();
    ASSERT_TRUE(all_ok);
  }
  EXPECT_EQ(counted, 0);
  EXPECT_EQ(probe.host_calls(), 0U);
  Result<Profiler> made = MakeProfiler(clock, options);
  ASSERT_TRUE(made.ok());
  EXPECT_EQ(State(made.value()),
            "host -/-/- device -/-/- events 0 dropped 0\n"
            "{\"traceEvents\":[],\"displayTimeUnit\":\"ns\",\"otherData\":"
            "{\"dropped_events\":0}}");
}

TEST(Profiler, AMovedFromProfilerIsDisabled) {
  ManualClock clock;
  Profiler first = Make(clock);
  ASSERT_TRUE(first.Enter("a").ok());
  Profiler second = std::move(first);
  // The moved-from state is what this test checks.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_FALSE(first.enabled());
  // The moved-from state is what this test checks.
  // NOLINTNEXTLINE(clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(first.Exit("a").ok());
  EXPECT_TRUE(second.enabled());
  ASSERT_TRUE(second.Exit("a").ok());
  const Result<ProfileReport> report = second.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(report->threads[0].regions[0].calls, 1);
}

TEST(Profiler, ScopedRegionOpensAndClosesAndKeepsARefusal) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  {
    const ScopedRegion region(&profiler, "scoped");
    EXPECT_TRUE(region.status().ok());
    Advance(clock, 9);
  }
  const std::string before = State(profiler);
  {
    const ScopedRegion refused(&profiler, "");
    EXPECT_EQ(refused.status().code(), ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(State(profiler), before);
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  ASSERT_EQ(report->threads[0].regions.size(), 1U);
  EXPECT_EQ(report->threads[0].regions[0].total, 9ns);
  EXPECT_EQ(report->threads[0].open_regions, 0U);
}

// Steps run one at a time by the main thread and two recording threads,
// which meet at a barrier before and after every step.
struct Step {
  int actor;  // 0 or 1: a recording thread; 2: the main thread
  std::function<void()> action;
};

void RunSteps(const std::vector<Step>& steps) {
  std::barrier<> barrier(3);
  auto worker = [&](int me) {
    for (const Step& step : steps) {
      barrier.arrive_and_wait();
      if (step.actor == me) {
        step.action();
      }
      barrier.arrive_and_wait();
    }
  };
  std::thread first(worker, 0);
  std::thread second(worker, 1);
  worker(2);
  first.join();
  second.join();
}

TEST(Profiler, ThreadsAreAttributedAndOrderedByTheirFirstCall) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  std::vector<Status> statuses;
  statuses.reserve(8);
  auto record = [&](Status status) { statuses.push_back(std::move(status)); };
  const std::vector<Step> steps = {
      {0, [&] { record(profiler.Enter("w")); }},
      {2, [&] { Advance(clock, 10); }},
      {1, [&] { record(profiler.Exit("w")); }},  // refused: none open on 1
      {1, [&] { record(profiler.Enter("w")); }},
      {2, [&] { Advance(clock, 5); }},
      {1, [&] { record(profiler.Count("items", 3)); }},
      {0, [&] { record(profiler.Exit("w")); }},
      {2, [&] { Advance(clock, 2); }},
      {1, [&] { record(profiler.Exit("w")); }},
  };
  RunSteps(steps);
  ASSERT_EQ(statuses.size(), 6U);
  EXPECT_TRUE(statuses[0].ok());
  EXPECT_EQ(statuses[1].code(), ErrorCode::kInvalidState);
  for (std::size_t k = 2; k < statuses.size(); ++k) {
    EXPECT_TRUE(statuses[k].ok()) << k;
  }
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  EXPECT_EQ(Describe(*report),
            "thread 0 open 0\n"
            " region w calls 1 total 15 self 15 min 15 max 15 host -/-/- "
            "device -/-/-\n"
            "thread 1 open 0\n"
            " region w calls 1 total 7 self 7 min 7 max 7 host -/-/- "
            "device -/-/-\n"
            " counter items 3\n"
            "host -/-/- device -/-/- events 5 dropped 0\n");
  const Result<std::string> trace = profiler.TraceJson();
  ASSERT_TRUE(trace.ok());
  EXPECT_EQ(*trace,
            "{\"traceEvents\":["
            "{\"name\":\"w\",\"ph\":\"B\",\"ts\":0.000,\"pid\":1,\"tid\":0},"
            "{\"name\":\"w\",\"ph\":\"B\",\"ts\":0.010,\"pid\":1,\"tid\":1},"
            "{\"name\":\"items\",\"ph\":\"C\",\"ts\":0.015,\"pid\":1,"
            "\"tid\":1,\"args\":{\"value\":3}},"
            "{\"name\":\"w\",\"ph\":\"E\",\"ts\":0.015,\"pid\":1,\"tid\":0},"
            "{\"name\":\"w\",\"ph\":\"E\",\"ts\":0.017,\"pid\":1,\"tid\":1}"
            "],\"displayTimeUnit\":\"ns\",\"otherData\":{\"dropped_events\":0}"
            "}");
}

TEST(Profiler, ConcurrentRecordingCountsExactly) {
  constexpr int kThreads = 8;
  constexpr int kCalls = 1000;
  Profiler profiler = Make(SteadyClock());
  std::vector<std::thread> threads;
  std::atomic<int> failures{0};
  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&] {
      for (int k = 0; k < kCalls; ++k) {
        const ScopedRegion region(&profiler, "work");
        if (!region.status().ok() || !profiler.Count("items", 1).ok()) {
          failures.fetch_add(1);
        }
      }
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  EXPECT_EQ(failures.load(), 0);
  const Result<ProfileReport> report = profiler.Report();
  ASSERT_TRUE(report.ok());
  ASSERT_EQ(report->threads.size(), static_cast<std::size_t>(kThreads));
  for (std::size_t t = 0; t < report->threads.size(); ++t) {
    const ThreadProfile& thread = report->threads[t];
    EXPECT_EQ(thread.index, t);
    ASSERT_EQ(thread.regions.size(), 1U);
    EXPECT_EQ(thread.regions[0].calls, kCalls);
    ASSERT_EQ(thread.counters.size(), 1U);
    EXPECT_EQ(thread.counters[0].total, kCalls);
    EXPECT_EQ(thread.open_regions, 0U);
  }
  EXPECT_EQ(report->trace_events,
            static_cast<std::size_t>(3 * kThreads * kCalls));
  EXPECT_EQ(report->dropped_events, 0U);
}

TEST(Profiler, ProfilingDoesNotChangeTheComputedNumbers) {
  // A sum whose terms round: the bits depend on the order of the additions.
  auto compute = [](Profiler* profiler) {
    const ScopedRegion region(profiler, "sum");
    if (profiler != nullptr) {
      EXPECT_TRUE(profiler->Count("terms", 100000).ok());
    }
    const Result<double> sum = ParallelReduce(
        ExecutionContext::Host(HostBackend::kSerial), Range<1>(100000), {},
        SumReducer<double>{},
        [](index_t i) { return 1.0 / (static_cast<double>(i) + 1.0); });
    EXPECT_TRUE(sum.ok());
    return sum.ok() ? *sum : 0.0;
  };
  const double plain = compute(nullptr);
  ProfilerOptions options;
  options.memory = &SystemMemoryProbe();
  Profiler enabled = Make(SteadyClock(), options);
  options.enabled = false;
  Profiler disabled = Make(SteadyClock(), options);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(compute(&enabled)),
            std::bit_cast<std::uint64_t>(plain));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(compute(&disabled)),
            std::bit_cast<std::uint64_t>(plain));
}

class TraceFile : public ::testing::Test {
 protected:
  void SetUp() override {
    directory_ = std::filesystem::path(::testing::TempDir()) /
                 ("imce_profile_" + std::to_string(::getpid()));
    std::filesystem::remove_all(directory_);
    ASSERT_TRUE(std::filesystem::create_directories(directory_));
  }
  void TearDown() override { std::filesystem::remove_all(directory_); }

  static std::string Read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()};
  }
  // The names in the directory, sorted.
  [[nodiscard]] std::vector<std::string> Listing() const {
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(directory_)) {
      names.push_back(entry.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
  }

  std::filesystem::path directory_;
};

TEST_F(TraceFile, WritesTheTraceAndReplacesAnEarlierFile) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  ASSERT_TRUE(profiler.Enter("a").ok());
  ASSERT_TRUE(profiler.Exit("a").ok());
  const std::filesystem::path path = directory_ / "trace.json";
  {
    std::ofstream earlier(path);
    earlier << "earlier content that is longer than nothing";
  }
  ASSERT_TRUE(profiler.WriteTrace(path.string()).ok());
  const Result<std::string> trace = profiler.TraceJson();
  ASSERT_TRUE(trace.ok());
  EXPECT_EQ(Read(path), *trace);
  EXPECT_EQ(Listing(), std::vector<std::string>{"trace.json"});
}

TEST_F(TraceFile, FailuresAreNamedAndLeaveNoFile) {
  ManualClock clock;
  Profiler profiler = Make(clock);
  EXPECT_EQ(profiler.WriteTrace("").code(), ErrorCode::kInvalidArgument);
  // A directory that does not exist: nothing can be created.
  const Status missing =
      profiler.WriteTrace((directory_ / "missing" / "trace.json").string());
  EXPECT_EQ(missing.code(), ErrorCode::kIo);
  EXPECT_TRUE(Listing().empty());
  // The target is a directory: the rename fails and the partial file goes.
  const std::filesystem::path target = directory_ / "target";
  ASSERT_TRUE(std::filesystem::create_directory(target));
  const Status renamed = profiler.WriteTrace(target.string());
  EXPECT_EQ(renamed.code(), ErrorCode::kIo);
  EXPECT_EQ(Listing(), std::vector<std::string>{"target"});
  EXPECT_TRUE(std::filesystem::is_directory(target));
  EXPECT_TRUE(std::filesystem::is_empty(target));
}

}  // namespace
}  // namespace imce
