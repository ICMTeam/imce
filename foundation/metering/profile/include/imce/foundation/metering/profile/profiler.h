// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Profiling of one request: scoped regions timed on a Clock, named
 *   counters, host and device memory sampled through a MemoryProbe, and a
 *   bounded trace exported in the Chrome trace event format.
 *
 * A Profiler belongs to one request (for example one solve). Code under it
 * opens and closes named regions (Enter/Exit, or a ScopedRegion), adds to
 * named counters (Count), and the request reads the result as a
 * ProfileReport and, optionally, as a trace.
 *
 * Rules, each tested by imce.foundation.metering.profile.profiler:
 *
 * - Clock: times are read from the Clock given to MakeProfiler (the steady
 *   clock in production, a ManualClock in tests); a region's duration is the
 *   clock's time at Exit minus its time at Enter.
 * - Regions: regions nest per thread; Exit closes the innermost open region
 *   of the calling thread and must name it. Statistics are kept per thread
 *   and per path (the names from the outermost open region to the region).
 * - Self time: the self time of a path is its total time minus the time its
 *   completed calls spent in child regions.
 * - Names: a region or counter name is 1 to 256 bytes of valid UTF-8 without
 *   control characters (U+0000 to U+001F and U+007F); another name is
 *   refused with kInvalidArgument.
 * - Refusals: a refused call (kInvalidArgument, kInvalidState, kOverflow)
 *   leaves the report and the trace as they were.
 * - Overflow: a duration, total time or counter that would leave the int64
 *   range is refused with kOverflow; Exit then leaves the region open.
 * - Memory: with a probe, the probe is read at MakeProfiler (request start),
 *   at each Enter and Exit, and at each Report (request end so far), under
 *   the recording lock. Only measured readings are kept (the
 *   ByteAmount::Measured of foundation.metering); a reading that fails or
 *   is estimated is left out, and the request counts it and names the last
 *   reason (the failure's ErrorCode, kUnsupported for an estimate).
 * - Threads are told apart by a token of their own, so a thread started
 *   after another has ended is a new thread even when the system reuses its
 *   std::thread::id.
 * - Trace: at most `trace_capacity` events are kept. An Enter is traced
 *   when its event and the event of its Exit both fit, so the trace stays
 *   balanced; each event not kept is counted in `dropped_events`. Region
 *   statistics are kept for traced and untraced calls alike.
 * - Disabled: a profiler made with `enabled = false` records nothing: Enter,
 *   Exit and Count return OK and change no state, and MakeProfiler, Enter,
 *   Exit, Count and ScopedRegion allocate no memory.
 * - Threads: the member functions may be called concurrently; one lock
 *   serialises the recording. A thread's index is the order of its first
 *   recorded call (0, 1, ...).
 *
 * The profiler reads the clock and the memory probe and writes only its own
 * records.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_METERING_PROFILE_PROFILER_H_
#define IMCE_FOUNDATION_METERING_PROFILE_PROFILER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"

namespace imce {
namespace internal_metering_profiler {
struct Factory;
}  // namespace internal_metering_profiler

/**
 * @brief The source of the memory readings of a Profiler.
 * @note The functions may be called concurrently.
 * @ingroup imce_foundation
 */
class MemoryProbe {
 public:
  /**
   * @brief Destroys the probe.
   * @ingroup imce_foundation
   */
  virtual ~MemoryProbe();

  /**
   * @brief The host memory in use now.
   * @return Bytes, or the reason no reading exists.
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Result<ByteAmount> HostBytes() const noexcept = 0;

  /**
   * @brief The device memory in use now.
   * @return Bytes, or the reason no reading exists (kUnavailable without a
   *   device).
   * @ingroup imce_foundation
   */
  [[nodiscard]] virtual Result<ByteAmount> DeviceBytes() const noexcept = 0;

 protected:
  /**
   * @brief Constructs the probe.
   * @ingroup imce_foundation
   */
  MemoryProbe() noexcept = default;
  /**
   * @brief Copies the probe.
   * @ingroup imce_foundation
   */
  MemoryProbe(const MemoryProbe&) noexcept = default;
  /**
   * @brief Copies the probe.
   * @return This probe.
   * @ingroup imce_foundation
   */
  MemoryProbe& operator=(const MemoryProbe&) noexcept = default;
  /**
   * @brief Moves the probe.
   * @ingroup imce_foundation
   */
  MemoryProbe(MemoryProbe&&) noexcept = default;
  /**
   * @brief Moves the probe.
   * @return This probe.
   * @ingroup imce_foundation
   */
  MemoryProbe& operator=(MemoryProbe&&) noexcept = default;
};

/**
 * @brief The probe of the process: CurrentHostMemory() for the host and the
 *   `used` memory of MeasureDeviceMemory() for the device
 *   (foundation.metering).
 * @return A probe that lives as long as the program.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] const MemoryProbe& SystemMemoryProbe() noexcept;

/**
 * @brief How a Profiler records.
 * @ingroup imce_foundation
 */
struct ProfilerOptions {
  /// False makes a profiler that records nothing (see the file's table).
  bool enabled = true;
  /// The largest number of trace events kept; 0 keeps none.
  std::size_t trace_capacity = std::size_t{1} << 16;
  /// The memory readings; null reads no memory. Must outlive the profiler.
  const MemoryProbe* memory = nullptr;
};

/**
 * @brief Memory readings of one kind (host or device).
 *
 * Each field is empty when no reading of its moment succeeded.
 * @ingroup imce_foundation
 */
struct MemoryUse {
  /// The reading at the start (MakeProfiler for a request, Enter for a
  /// region's first call).
  std::optional<std::uint64_t> start_bytes;
  /// The reading at the end (Report for a request, Exit for a region's
  /// last completed call).
  std::optional<std::uint64_t> end_bytes;
  /// The largest reading over the request, or over the calls of a region
  /// (its Enter and Exit and those of the regions nested in it on the same
  /// thread).
  std::optional<std::uint64_t> peak_bytes;
  /// Readings left out (failed or estimated); counted for the request only,
  /// 0 for a region.
  std::int64_t left_out = 0;
  /// Why the last left-out reading was left out: its ErrorCode, or
  /// kUnsupported for an estimated amount; kOk when none was left out. For
  /// the request only.
  ErrorCode last_failure = ErrorCode::kOk;
};

/**
 * @brief The statistics of one region path on one thread.
 * @ingroup imce_foundation
 */
struct RegionStats {
  /// The region names from the outermost to this region.
  std::vector<std::string> path;
  /// Completed calls (Enter followed by its Exit).
  std::int64_t calls = 0;
  /// Sum of the durations of the completed calls.
  Nanoseconds total{0};
  /// total minus the time the completed calls spent in child regions.
  Nanoseconds self{0};
  /// Shortest completed call.
  Nanoseconds min{0};
  /// Longest completed call.
  Nanoseconds max{0};
  /// Host memory over the region's calls.
  MemoryUse host;
  /// Device memory over the region's calls.
  MemoryUse device;
};

/**
 * @brief The total of one counter on one thread.
 * @ingroup imce_foundation
 */
struct CounterStats {
  /// The counter's name.
  std::string name;
  /// The sum of every Count of the counter on the thread.
  std::int64_t total = 0;
};

/**
 * @brief What one thread recorded.
 * @ingroup imce_foundation
 */
struct ThreadProfile {
  /// The thread's index (order of its first recorded call).
  std::size_t index = 0;
  /// Region paths in pre-order: a path before its children, children in
  /// the order of their first Enter.
  std::vector<RegionStats> regions;
  /// Counters in the order of their first Count.
  std::vector<CounterStats> counters;
  /// Regions entered and not yet exited.
  std::size_t open_regions = 0;
};

/**
 * @brief The profile of one request.
 * @ingroup imce_foundation
 */
struct ProfileReport {
  /// The threads in index order.
  std::vector<ThreadProfile> threads;
  /// Host memory over the request.
  MemoryUse host;
  /// Device memory over the request.
  MemoryUse device;
  /// Trace events kept.
  std::size_t trace_events = 0;
  /// Trace events not kept for lack of capacity.
  std::size_t dropped_events = 0;
};

/**
 * @brief The recorder of one request (see the file's table of rules).
 *
 * Made by MakeProfiler. Movable; a moved-from profiler records nothing, as
 * a disabled one.
 * @ingroup imce_foundation
 */
class Profiler {
 public:
  /**
   * @brief A disabled profiler.
   * @ingroup imce_foundation
   */
  Profiler() noexcept;
  Profiler(const Profiler&) = delete;
  Profiler& operator=(const Profiler&) = delete;
  /**
   * @brief Moves the profiler; `other` becomes disabled.
   * @param[in,out] other The profiler to move from.
   * @ingroup imce_foundation
   */
  Profiler(Profiler&& other) noexcept;
  /**
   * @brief Moves the profiler; `other` becomes disabled.
   * @param[in,out] other The profiler to move from.
   * @return This profiler.
   * @ingroup imce_foundation
   */
  Profiler& operator=(Profiler&& other) noexcept;
  /**
   * @brief Destroys the profiler.
   * @ingroup imce_foundation
   */
  ~Profiler();

  /**
   * @brief Whether the profiler records.
   * @return False for a disabled or moved-from profiler.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool enabled() const noexcept { return impl_ != nullptr; }

  /**
   * @brief Opens region `name` on the calling thread.
   * @param[in] name The region's name.
   * @return OK; kInvalidArgument for a name outside the rule;
   *   kAllocation when memory for the record cannot be had.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status Enter(std::string_view name) noexcept;

  /**
   * @brief Closes the innermost open region of the calling thread.
   * @param[in] name Its name.
   * @return OK; kInvalidState when the thread has no open region or the
   *   innermost one has another name; kOverflow when the call's duration,
   *   the path's total time or the time the enclosing call spent in child
   *   regions would pass the largest int64 (the region stays open).
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status Exit(std::string_view name) noexcept;

  /**
   * @brief Adds `delta` to the calling thread's counter `name`.
   * @param[in] name The counter's name.
   * @param[in] delta The amount, of either sign.
   * @return OK; kInvalidArgument for a name outside the rule; kOverflow
   *   when the total would leave the int64 range; kAllocation when memory
   *   for the record cannot be had.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status Count(std::string_view name,
                             std::int64_t delta) noexcept;

  /**
   * @brief The profile so far; reads the memory probe for the request's
   *   end and keeps that reading in the request's peak and left-out
   *   count.
   * @return The report; kAllocation when memory for it cannot be had.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<ProfileReport> Report() const noexcept;

  /**
   * @brief The trace in the Chrome trace event format.
   *
   * One JSON object: `{"traceEvents":[...],"displayTimeUnit":"ns",
   * "otherData":{"dropped_events":N}}`. Each event is
   * `{"name":S,"ph":P,"ts":T,"pid":1,"tid":I}`, with P `B` (Enter), `E`
   * (Exit) or `C` (Count, which adds `"args":{"value":V}`, the counter's
   * total on its thread after the Count), I the thread's index and T the
   * time since MakeProfiler in microseconds, written exactly as an integer
   * part, a point and three digits. Events are in recording order; S is the
   * name with `"` and `\` escaped by a backslash. A disabled profiler gives
   * the object with no event.
   * @return The JSON text; kAllocation when memory for it cannot be had.
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<std::string> TraceJson() const noexcept;

  /**
   * @brief Writes TraceJson() to the file `path`.
   *
   * As WriteFileAtomically(path, TraceJson()).
   * @param[in] path The file to write.
   * @return As WriteFileAtomically(); kAllocation as TraceJson().
   * @ingroup imce_foundation
   */
  [[nodiscard]] Status WriteTrace(const std::string& path) const noexcept;

 private:
  friend struct internal_metering_profiler::Factory;
  struct Impl;
  explicit Profiler(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

/**
 * @brief A profiler for one request.
 * @param[in] clock The clock of every time; must outlive the profiler.
 * @param[in] options How to record.
 * @return The profiler (disabled when `options.enabled` is false, made
 *   without allocating); kAllocation when memory for the trace buffer
 *   cannot be had.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Profiler> MakeProfiler(
    const Clock& clock, const ProfilerOptions& options) noexcept;

/**
 * @brief Writes `text` to the file `path` so that `path` holds either its
 *   earlier content or all of `text`.
 *
 * Creates `path` followed by `.partial` as a new file (O_CREAT | O_EXCL |
 * O_NOFOLLOW: an existing file or link of that name is not opened and not
 * removed), writes `text` to it, and renames it to `path`. On a failure
 * after the creation the `.partial` file this call created is removed. Two
 * concurrent calls for one path do not share the `.partial` file: the
 * second is refused.
 * @param[in] path The file.
 * @param[in] text Its new content.
 * @return OK; kInvalidArgument for an empty path or one holding a NUL
 *   byte; kIo, with the system's error number as native code, when the
 *   `.partial` file exists or cannot be created, written or renamed.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteFileAtomically(const std::string& path,
                                         std::string_view text) noexcept;

/**
 * @brief A region open from construction to destruction.
 *
 * Calls Enter on construction and Exit on destruction; with a null or
 * disabled profiler it does nothing. The status of Enter is kept;
 * when Enter failed, the destructor does not call Exit. The status of the
 * Exit is not available: a caller that must see it (kOverflow) calls Enter
 * and Exit itself.
 * @ingroup imce_foundation
 */
class ScopedRegion {
 public:
  /**
   * @brief Opens region `name` on `profiler`.
   * @param[in] profiler The profiler, or null; must outlive the region.
   * @param[in] name The region's name; its bytes must outlive the region.
   * @ingroup imce_foundation
   */
  ScopedRegion(Profiler* profiler, std::string_view name) noexcept;
  ScopedRegion(const ScopedRegion&) = delete;
  ScopedRegion& operator=(const ScopedRegion&) = delete;
  ScopedRegion(ScopedRegion&&) = delete;
  ScopedRegion& operator=(ScopedRegion&&) = delete;
  /**
   * @brief Closes the region when it was opened.
   * @ingroup imce_foundation
   */
  ~ScopedRegion();

  /**
   * @brief The status of the Enter.
   * @return OK when the region was opened or nothing was to be recorded.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Status& status() const noexcept { return status_; }

 private:
  Profiler* profiler_;
  std::string_view name_;
  Status status_;
  bool open_ = false;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_METERING_PROFILE_PROFILER_H_
