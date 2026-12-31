// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/metering/profile/profiler.h"

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/foundation/metering/resources.h"
#include "utf8_internal.h"

namespace imce {
namespace internal_metering_profiler {
namespace {

constexpr std::size_t kMaxNameBytes = 256;
constexpr std::size_t kNoParent = std::numeric_limits<std::size_t>::max();

bool ValidName(std::string_view name) noexcept {
  if (name.empty() || name.size() > kMaxNameBytes) {
    return false;
  }
  std::size_t at = 0;
  while (at < name.size()) {
    const auto lead = static_cast<unsigned char>(name[at]);
    if (lead < 0x20U || lead == 0x7FU) {
      return false;
    }
    const std::size_t length = internal_metering_utf8::SequenceLength(lead);
    if (length == 0 ||
        !internal_metering_utf8::WellFormedSequence(name, at, length)) {
      return false;
    }
    at += length;
  }
  return true;
}

Status InvalidName() {
  return Status(ErrorCode::kInvalidArgument,
                "a profile name is 1 to 256 bytes of UTF-8 without control "
                "characters");
}

Status NoMemory() {
  return Status(ErrorCode::kAllocation, "profiler: out of memory");
}

void Raise(std::optional<std::uint64_t>& peak,
           std::optional<std::uint64_t> reading) noexcept {
  if (reading && (!peak || *reading > *peak)) {
    peak = reading;
  }
}

// One reading: the measured bytes, or why there are none (the reading's
// error code, kUnsupported for an estimated amount); kOk without a probe.
struct Reading {
  std::optional<std::uint64_t> bytes;
  ErrorCode failure = ErrorCode::kOk;
};

Reading Read(const Result<ByteAmount>& reading) noexcept {
  if (!reading.ok()) {
    return {std::nullopt, reading.status().code()};
  }
  if (!reading.value().measured()) {
    return {std::nullopt, ErrorCode::kUnsupported};
  }
  return {reading.value().bytes(), ErrorCode::kOk};
}

struct Sample {
  Reading host;
  Reading device;
};

Sample TakeSample(const MemoryProbe* probe) noexcept {
  if (probe == nullptr) {
    return {};
  }
  return {Read(probe->HostBytes()), Read(probe->DeviceBytes())};
}

// Keeps a reading in the request's record of one kind of memory.
void Record(MemoryUse& use, const Reading& reading) noexcept {
  if (reading.failure != ErrorCode::kOk) {
    ++use.left_out;
    use.last_failure = reading.failure;
  }
  Raise(use.peak_bytes, reading.bytes);
}

// The token of the calling thread: unique for the life of the process,
// unlike std::thread::id, which a later thread may reuse.
std::uint64_t ThreadToken() noexcept {
  static std::atomic<std::uint64_t> next{0};
  thread_local const std::uint64_t token = next.fetch_add(1);
  return token;
}

struct Node {
  std::uint32_t name = 0;
  std::size_t parent = kNoParent;
  std::vector<std::size_t> children;
  bool entered = false;
  std::int64_t calls = 0;
  std::int64_t total = 0;
  std::int64_t children_total = 0;
  std::int64_t min = 0;
  std::int64_t max = 0;
  MemoryUse host;
  MemoryUse device;
};

struct Frame {
  std::size_t node = 0;
  std::int64_t start = 0;
  std::int64_t child_time = 0;
  bool traced = false;
};

struct Counter {
  std::uint32_t name = 0;
  std::int64_t total = 0;
};

struct ThreadState {
  std::vector<Node> nodes;
  std::vector<std::size_t> roots;
  std::vector<Frame> frames;
  std::vector<Counter> counters;
  std::map<std::uint32_t, std::size_t> counter_index;
};

enum class Phase : char { kBegin = 'B', kEnd = 'E', kCounter = 'C' };

struct Event {
  Phase phase = Phase::kBegin;
  std::uint32_t thread = 0;
  std::uint32_t name = 0;
  std::int64_t time = 0;
  std::int64_t value = 0;
};

void AppendEscaped(std::string& out, std::string_view text) {
  for (const char c : text) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
}

// Writes `time - start` nanoseconds, `start <= time`, as microseconds.
void AppendMicroseconds(std::string& out, std::int64_t time,
                        std::int64_t start) {
  // The difference of two int64 times is below 2^64: exact in uint64.
  const std::uint64_t nanoseconds =
      static_cast<std::uint64_t>(time) - static_cast<std::uint64_t>(start);
  char buffer[48];
  const int written =
      std::snprintf(buffer, sizeof(buffer), "%" PRIu64 ".%03" PRIu64,
                    nanoseconds / 1000, nanoseconds % 1000);
  out.append(buffer, static_cast<std::size_t>(written));
}

}  // namespace
}  // namespace internal_metering_profiler

struct Profiler::Impl {
  using Node = internal_metering_profiler::Node;
  using Frame = internal_metering_profiler::Frame;
  using ThreadState = internal_metering_profiler::ThreadState;
  using Event = internal_metering_profiler::Event;
  using Phase = internal_metering_profiler::Phase;

  Impl(const Clock& clock_in, const ProfilerOptions& options)
      : clock(&clock_in),
        probe(options.memory),
        capacity(options.trace_capacity) {}

  const Clock* clock;
  const MemoryProbe* probe;
  std::size_t capacity;
  std::int64_t start_time = 0;
  // The request's memory: start, peak and left-out readings; Report keeps
  // its reading here too.
  mutable MemoryUse host;
  mutable MemoryUse device;

  mutable std::mutex mutex;
  std::vector<std::string> names;
  std::map<std::string, std::uint32_t, std::less<>> name_index;
  std::map<std::uint64_t, std::size_t> thread_index;
  std::vector<ThreadState> threads;
  std::vector<Event> events;
  std::size_t pending_ends = 0;
  std::size_t dropped = 0;

  // The id of `name`, interned if new. Throws std::bad_alloc.
  std::uint32_t Intern(std::string_view name) {
    const auto found = name_index.find(name);
    if (found != name_index.end()) {
      return found->second;
    }
    const auto id = static_cast<std::uint32_t>(names.size());
    names.emplace_back(name);
    try {
      name_index.emplace(std::string(name), id);
    } catch (...) {
      names.pop_back();
      throw;
    }
    return id;
  }

  // The calling thread's state, made if new. Throws std::bad_alloc.
  std::pair<std::size_t, ThreadState*> CurrentThread() {
    const std::uint64_t id = internal_metering_profiler::ThreadToken();
    const auto found = thread_index.find(id);
    if (found != thread_index.end()) {
      return {found->second, &threads[found->second]};
    }
    threads.emplace_back();
    try {
      thread_index.emplace(id, threads.size() - 1);
    } catch (...) {
      threads.pop_back();
      throw;
    }
    return {threads.size() - 1, &threads.back()};
  }

  // The memory readings of every open frame and the request.
  void Absorb(ThreadState& state,
              const internal_metering_profiler::Sample& sample) noexcept {
    internal_metering_profiler::Record(host, sample.host);
    internal_metering_profiler::Record(device, sample.device);
    for (const Frame& frame : state.frames) {
      Node& node = state.nodes[frame.node];
      internal_metering_profiler::Raise(node.host.peak_bytes,
                                        sample.host.bytes);
      internal_metering_profiler::Raise(node.device.peak_bytes,
                                        sample.device.bytes);
    }
  }

  // The node of `name` under the innermost open frame. Throws
  // std::bad_alloc; then nothing changed but possibly an interned name.
  static std::size_t ChildNode(ThreadState& state, std::uint32_t name) {
    const std::size_t parent = state.frames.empty()
                                   ? internal_metering_profiler::kNoParent
                                   : state.frames.back().node;
    auto siblings = [&]() -> std::vector<std::size_t>& {
      return state.frames.empty() ? state.roots : state.nodes[parent].children;
    };
    for (const std::size_t index : siblings()) {
      if (state.nodes[index].name == name) {
        return index;
      }
    }
    // Both reservations come before any change, and the list of siblings
    // is taken after the nodes may have moved.
    state.nodes.reserve(state.nodes.size() + 1);
    std::vector<std::size_t>& list = siblings();
    list.reserve(list.size() + 1);
    Node node;
    node.name = name;
    node.parent = parent;
    state.nodes.push_back(std::move(node));
    list.push_back(state.nodes.size() - 1);
    return state.nodes.size() - 1;
  }

  [[nodiscard]] bool Fits(std::size_t count) const noexcept {
    return events.size() + pending_ends <= capacity &&
           capacity - events.size() - pending_ends >= count;
  }

  Status Enter(std::string_view name) {
    const std::lock_guard<std::mutex> lock(mutex);
    const std::uint32_t id = Intern(name);
    auto [thread, state] = CurrentThread();
    const std::size_t node = ChildNode(*state, id);
    state->frames.reserve(state->frames.size() + 1);
    const bool traced = Fits(2);
    if (traced) {
      events.reserve(events.size() + 1);
    }
    const internal_metering_profiler::Sample sample =
        internal_metering_profiler::TakeSample(probe);
    const std::int64_t now = clock->Now().count();
    Node& entered = state->nodes[node];
    if (!entered.entered) {
      entered.entered = true;
      entered.host.start_bytes = sample.host.bytes;
      entered.device.start_bytes = sample.device.bytes;
    }
    state->frames.push_back(Frame{node, now, 0, traced});
    Absorb(*state, sample);
    if (traced) {
      events.push_back(
          Event{Phase::kBegin, static_cast<std::uint32_t>(thread), id, now, 0});
      ++pending_ends;
    } else {
      ++dropped;
    }
    return Status::Ok();
  }

  Status Exit(std::string_view name) {
    const std::lock_guard<std::mutex> lock(mutex);
    const std::int64_t now = clock->Now().count();
    const auto found =
        thread_index.find(internal_metering_profiler::ThreadToken());
    if (found == thread_index.end() || threads[found->second].frames.empty()) {
      return Status(ErrorCode::kInvalidState,
                    "profiler: Exit without an open region on this thread");
    }
    ThreadState& state = threads[found->second];
    const Frame frame = state.frames.back();
    Node& node = state.nodes[frame.node];
    if (names[node.name] != name) {
      return Status(ErrorCode::kInvalidState,
                    "profiler: Exit names another region than the innermost "
                    "open one");
    }
    std::int64_t duration = 0;
    std::int64_t total = 0;
    std::int64_t parent_child_time = 0;
    const bool nested = state.frames.size() > 1;
    if (__builtin_sub_overflow(now, frame.start, &duration) ||
        __builtin_add_overflow(node.total, duration, &total) ||
        (nested && __builtin_add_overflow(
                       state.frames[state.frames.size() - 2].child_time,
                       duration, &parent_child_time))) {
      return Status(ErrorCode::kOverflow,
                    "profiler: the total time of a region overflows");
    }
    const internal_metering_profiler::Sample sample =
        internal_metering_profiler::TakeSample(probe);
    Absorb(state, sample);
    node.total = total;
    node.children_total += frame.child_time;
    node.min = node.calls == 0 ? duration : std::min(node.min, duration);
    node.max = node.calls == 0 ? duration : std::max(node.max, duration);
    ++node.calls;
    node.host.end_bytes = sample.host.bytes;
    node.device.end_bytes = sample.device.bytes;
    state.frames.pop_back();
    if (nested) {
      state.frames.back().child_time = parent_child_time;
    }
    if (frame.traced) {
      events.push_back(Event{Phase::kEnd,
                             static_cast<std::uint32_t>(found->second),
                             node.name, now, 0});
      --pending_ends;
    } else {
      ++dropped;
    }
    return Status::Ok();
  }

  Status Count(std::string_view name, std::int64_t delta) {
    const std::lock_guard<std::mutex> lock(mutex);
    const std::uint32_t id = Intern(name);
    auto [thread, state] = CurrentThread();
    std::size_t index = 0;
    const auto found = state->counter_index.find(id);
    if (found == state->counter_index.end()) {
      state->counters.reserve(state->counters.size() + 1);
      index = state->counters.size();
    } else {
      index = found->second;
    }
    const std::int64_t old_total =
        index < state->counters.size() ? state->counters[index].total : 0;
    std::int64_t total = 0;
    if (__builtin_add_overflow(old_total, delta, &total)) {
      return Status(ErrorCode::kOverflow,
                    "profiler: a counter leaves the int64 range");
    }
    const bool traced = Fits(1);
    if (traced) {
      events.reserve(events.size() + 1);
    }
    if (index == state->counters.size()) {
      state->counter_index.emplace(id, index);
      state->counters.push_back(internal_metering_profiler::Counter{id, 0});
    }
    state->counters[index].total = total;
    if (traced) {
      events.push_back(Event{Phase::kCounter,
                             static_cast<std::uint32_t>(thread), id,
                             clock->Now().count(), total});
    } else {
      ++dropped;
    }
    return Status::Ok();
  }

  void AppendRegions(const ThreadState& state, std::size_t index,
                     std::vector<std::string>& path,
                     std::vector<RegionStats>& out) const {
    const Node& node = state.nodes[index];
    path.push_back(names[node.name]);
    RegionStats stats;
    stats.path = path;
    stats.calls = node.calls;
    stats.total = Nanoseconds(node.total);
    stats.self = Nanoseconds(node.total - node.children_total);
    stats.min = Nanoseconds(node.min);
    stats.max = Nanoseconds(node.max);
    stats.host = node.host;
    stats.device = node.device;
    out.push_back(std::move(stats));
    for (const std::size_t child : node.children) {
      AppendRegions(state, child, path, out);
    }
    path.pop_back();
  }

  ProfileReport Report() const {
    const std::lock_guard<std::mutex> lock(mutex);
    const internal_metering_profiler::Sample end =
        internal_metering_profiler::TakeSample(probe);
    internal_metering_profiler::Record(host, end.host);
    internal_metering_profiler::Record(device, end.device);
    host.end_bytes = end.host.bytes;
    device.end_bytes = end.device.bytes;
    ProfileReport report;
    for (std::size_t t = 0; t < threads.size(); ++t) {
      const ThreadState& state = threads[t];
      ThreadProfile thread;
      thread.index = t;
      std::vector<std::string> path;
      for (const std::size_t root : state.roots) {
        AppendRegions(state, root, path, thread.regions);
      }
      for (const internal_metering_profiler::Counter& counter :
           state.counters) {
        thread.counters.push_back(
            CounterStats{names[counter.name], counter.total});
      }
      thread.open_regions = state.frames.size();
      report.threads.push_back(std::move(thread));
    }
    report.host = host;
    report.device = device;
    report.trace_events = events.size();
    report.dropped_events = dropped;
    return report;
  }

  std::string TraceJson() const {
    const std::lock_guard<std::mutex> lock(mutex);
    std::string out = R"({"traceEvents":[)";
    bool first = true;
    for (const Event& event : events) {
      if (!first) {
        out.push_back(',');
      }
      first = false;
      out += R"({"name":")";
      internal_metering_profiler::AppendEscaped(out, names[event.name]);
      out += R"(","ph":")";
      out.push_back(static_cast<char>(event.phase));
      out += R"(","ts":)";
      internal_metering_profiler::AppendMicroseconds(out, event.time,
                                                     start_time);
      out += R"(,"pid":1,"tid":)";
      out += std::to_string(event.thread);
      if (event.phase == Phase::kCounter) {
        out += R"(,"args":{"value":)";
        out += std::to_string(event.value);
        out.push_back('}');
      }
      out.push_back('}');
    }
    out += R"(],"displayTimeUnit":"ns","otherData":{"dropped_events":)";
    out += std::to_string(dropped);
    out += "}}";
    return out;
  }
};

MemoryProbe::~MemoryProbe() = default;

namespace internal_metering_profiler {
namespace {

class SystemProbe final : public MemoryProbe {
 public:
  [[nodiscard]] Result<ByteAmount> HostBytes() const noexcept override {
    return CurrentHostMemory();
  }
  [[nodiscard]] Result<ByteAmount> DeviceBytes() const noexcept override {
    const Result<DeviceMemory> device = MeasureDeviceMemory();
    if (!device.ok()) {
      return device.status();
    }
    return device.value().used;
  }
};

}  // namespace
}  // namespace internal_metering_profiler

const MemoryProbe& SystemMemoryProbe() noexcept {
  static const internal_metering_profiler::SystemProbe probe;
  return probe;
}

Profiler::Profiler() noexcept = default;
Profiler::Profiler(std::unique_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}
Profiler::Profiler(Profiler&& other) noexcept = default;
Profiler& Profiler::operator=(Profiler&& other) noexcept = default;
Profiler::~Profiler() = default;

Status Profiler::Enter(std::string_view name) noexcept {
  if (!impl_) {
    return Status::Ok();
  }
  if (!internal_metering_profiler::ValidName(name)) {
    return internal_metering_profiler::InvalidName();
  }
  try {
    return impl_->Enter(name);
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

Status Profiler::Exit(std::string_view name) noexcept {
  if (!impl_) {
    return Status::Ok();
  }
  try {
    return impl_->Exit(name);
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

Status Profiler::Count(std::string_view name, std::int64_t delta) noexcept {
  if (!impl_) {
    return Status::Ok();
  }
  if (!internal_metering_profiler::ValidName(name)) {
    return internal_metering_profiler::InvalidName();
  }
  try {
    return impl_->Count(name, delta);
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

Result<ProfileReport> Profiler::Report() const noexcept {
  if (!impl_) {
    return ProfileReport{};
  }
  try {
    return impl_->Report();
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

Result<std::string> Profiler::TraceJson() const noexcept {
  try {
    if (!impl_) {
      return std::string(
          R"({"traceEvents":[],"displayTimeUnit":"ns","otherData":)"
          R"({"dropped_events":0}})");
    }
    return impl_->TraceJson();
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

Status Profiler::WriteTrace(const std::string& path) const noexcept {
  if (path.empty()) {
    return Status(ErrorCode::kInvalidArgument, "profiler: empty trace path");
  }
  const Result<std::string> text = TraceJson();
  if (!text.ok()) {
    return text.status();
  }
  return WriteFileAtomically(path, text.value());
}

Status WriteFileAtomically(const std::string& path,
                           std::string_view text) noexcept {
  if (path.empty() || path.find('\0') != std::string::npos) {
    return Status(ErrorCode::kInvalidArgument,
                  "write: the path is empty or holds a NUL byte");
  }
  std::string partial;
  try {
    partial = path + ".partial";
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
  const int file =
      ::open(partial.c_str(),
             O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
  if (file < 0) {
    return Status(ErrorCode::kIo, "write: cannot create the .partial file", {},
                  errno);
  }
  int error = 0;
  std::size_t done = 0;
  while (done < text.size() && error == 0) {
    const ssize_t written =
        ::write(file, text.data() + done, text.size() - done);
    if (written > 0) {
      done += static_cast<std::size_t>(written);
    } else if (written == 0) {
      error = EIO;
    } else if (errno != EINTR) {
      error = errno;
    }
  }
  if (::close(file) != 0 && error == 0) {
    error = errno;
  }
  if (error != 0) {
    static_cast<void>(::unlink(partial.c_str()));
    return Status(ErrorCode::kIo, "write: cannot write the .partial file", {},
                  error);
  }
  if (::rename(partial.c_str(), path.c_str()) != 0) {
    error = errno;
    static_cast<void>(::unlink(partial.c_str()));
    return Status(ErrorCode::kIo, "write: cannot rename the .partial file", {},
                  error);
  }
  return Status::Ok();
}

namespace internal_metering_profiler {

struct Factory {
  static Result<Profiler> Make(const Clock& clock,
                               const ProfilerOptions& options) {
    auto impl = std::make_unique<Profiler::Impl>(clock, options);
    impl->events.reserve(options.trace_capacity);
    const Sample start = TakeSample(impl->probe);
    impl->host.start_bytes = start.host.bytes;
    impl->device.start_bytes = start.device.bytes;
    Record(impl->host, start.host);
    Record(impl->device, start.device);
    impl->start_time = clock.Now().count();
    return Profiler(std::move(impl));
  }
};

}  // namespace internal_metering_profiler

Result<Profiler> MakeProfiler(const Clock& clock,
                              const ProfilerOptions& options) noexcept {
  if (!options.enabled) {
    return Profiler();
  }
  try {
    return internal_metering_profiler::Factory::Make(clock, options);
  } catch (const std::exception&) {
    return internal_metering_profiler::NoMemory();
  }
}

ScopedRegion::ScopedRegion(Profiler* profiler, std::string_view name) noexcept
    : profiler_(profiler), name_(name) {
  if (profiler_ != nullptr && profiler_->enabled()) {
    status_ = profiler_->Enter(name_);
    open_ = status_.ok();
  }
}

ScopedRegion::~ScopedRegion() {
  if (open_) {
    static_cast<void>(profiler_->Exit(name_));
  }
}

}  // namespace imce
