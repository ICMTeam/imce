// SPDX-License-Identifier: Apache-2.0
// ADR 0012 conformance test. Runs prototypes A and B on the host and, when
// the build has CUDA and a device is present, on the device, and compares
// each result bit for bit with the exact oracle of ADR 0012 item 7. Checks
// that access from the wrong memory space is rejected, that data reach and
// leave the device only through explicit copies, and that results are read
// only after completion. With --require-device a missing device fails.
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "imce/adr0012/exec.h"
#include "upper.h"

namespace {

using imce::adr0012::Buffer;
using imce::adr0012::Space;
using imce::adr0012::Status;
using imce::adr0012::View;

int g_failures = 0;

void Expect(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
  if (!ok) {
    ++g_failures;
  }
}

void ExpectStatus(Status got, Status want, const std::string& what) {
  Expect(got == want, what + " -> " + imce::adr0012::StatusName(got));
}

const char* SpaceName(Space space) {
  return space == Space::kHost ? "host" : "device";
}

// A buffer in the space holding values, filled through an explicit copy
// from host memory.
Status Upload(Space space, const std::vector<double>& values, Buffer* out) {
  Buffer host;
  Status status = Buffer::Create(Space::kHost, values.size(), &host);
  if (status != Status::kOk) {
    return status;
  }
  double* data = nullptr;
  status = host.HostData(&data);
  if (status != Status::kOk) {
    return status;
  }
  std::copy(values.begin(), values.end(), data);
  status = Buffer::Create(space, values.size(), out);
  return status == Status::kOk ? imce::adr0012::Copy(host, *out) : status;
}

// The values of a buffer, read on the host after an explicit copy.
Status Download(const Buffer& buffer, std::vector<double>* values) {
  Buffer host;
  Status status = Buffer::Create(Space::kHost, buffer.size(), &host);
  if (status == Status::kOk) {
    status = imce::adr0012::Copy(buffer, host);
  }
  double* data = nullptr;
  if (status == Status::kOk) {
    status = host.HostData(&data);
  }
  if (status == Status::kOk) {
    values->assign(data, data + buffer.size());
  }
  return status;
}

bool BitEqual(const std::vector<double>& got, const std::vector<double>& want) {
  return got.size() == want.size() &&
         std::memcmp(got.data(), want.data(), got.size() * sizeof(double)) == 0;
}

std::string Show(const std::vector<double>& values) {
  std::string text = "[";
  for (std::size_t i = 0; i < values.size(); ++i) {
    char item[32];
    std::snprintf(item, sizeof(item), "%s%.17g", i == 0 ? "" : ", ", values[i]);
    text += item;
  }
  return text + "]";
}

void PrototypeA(Space space) {
  // ADR 0012 item 7: input [1, 2, 4, 8], h = 0.5 -> [2, 4, 8].
  const std::vector<double> want = {2.0, 4.0, 8.0};
  Buffer u;
  Buffer out;
  Status status = Upload(space, {1.0, 2.0, 4.0, 8.0}, &u);
  if (status == Status::kOk) {
    status = Buffer::Create(space, 3, &out);
  }
  if (status == Status::kOk) {
    status = imce::adr0012::upper::ForwardDifference(u.view(), 0.5, out.view());
  }
  if (status == Status::kOk) {
    status = imce::adr0012::Fence(space);
  }
  std::vector<double> got;
  if (status == Status::kOk) {
    status = Download(out, &got);
  }
  Expect(status == Status::kOk && BitEqual(got, want),
         std::string("prototype A on ") + SpaceName(space) + ": " + Show(got) +
             " == [2, 4, 8] bit for bit (" + imce::adr0012::StatusName(status) +
             ")");
}

void PrototypeB(Space space) {
  // ADR 0012 item 7: x = 0..3 (period 4), u = [0, 2, 4, 6],
  // s = [0.25, 0.5, 1.25, 2.0], values at x - s -> [1.5, 1.0, 1.5, 2.0].
  const std::vector<double> want = {1.5, 1.0, 1.5, 2.0};
  Buffer u;
  Buffer shift;
  Buffer out;
  Status status = Upload(space, {0.0, 2.0, 4.0, 6.0}, &u);
  if (status == Status::kOk) {
    status = Upload(space, {0.25, 0.5, 1.25, 2.0}, &shift);
  }
  if (status == Status::kOk) {
    status = Buffer::Create(space, 4, &out);
  }
  if (status == Status::kOk) {
    status = imce::adr0012::upper::PeriodicGather(space, u.view(), shift.view(),
                                                  out.view());
  }
  if (status == Status::kOk) {
    status = imce::adr0012::Fence(space);
  }
  std::vector<double> got;
  if (status == Status::kOk) {
    status = Download(out, &got);
  }
  Expect(status == Status::kOk && BitEqual(got, want),
         std::string("prototype B on ") + SpaceName(space) + ": " + Show(got) +
             " == [1.5, 1, 1.5, 2] bit for bit (" +
             imce::adr0012::StatusName(status) + ")");
}

void Reduction(Space space) {
  // 1 + 2 + 4 + 8 = 15, exact in any order.
  Buffer u;
  Status status = Upload(space, {1.0, 2.0, 4.0, 8.0}, &u);
  double sum = 0.0;
  if (status == Status::kOk) {
    const View v = u.view();
    status = imce::adr0012::ParallelReduce(
        space, v.size, {v},
        [=] IMCE_HOST_DEVICE(std::size_t i) { return v[i]; }, &sum);
  }
  Expect(status == Status::kOk && sum == 15.0,
         std::string("ParallelReduce on ") + SpaceName(space) +
             ": 1 + 2 + 4 + 8 == 15 (" + imce::adr0012::StatusName(status) +
             ")");
}

void Rejections(bool device) {
  // A view tagged with the other space is rejected before anything runs.
  std::vector<double> storage(4, 0.0);
  const View device_tagged{storage.data(), storage.size(), Space::kDevice};
  const View host_view{storage.data(), storage.size(), Space::kHost};
  ExpectStatus(imce::adr0012::ParallelFor(Space::kHost, 4, {device_tagged},
                                          [] IMCE_HOST_DEVICE(std::size_t) {}),
               Status::kWrongSpace, "host ParallelFor on a device view");
  ExpectStatus(imce::adr0012::LinearCombination(1.0, host_view, 1.0, host_view,
                                                device_tagged),
               Status::kWrongSpace,
               "LinearCombination mixing host and device views");
  Buffer d;
  const Status made = Buffer::Create(Space::kDevice, 4, &d);
  if (!device) {
    ExpectStatus(made, Status::kUnavailable,
                 "device buffer in a build or host without a device");
    ExpectStatus(
        imce::adr0012::ParallelFor(Space::kDevice, 4, {},
                                   [] IMCE_HOST_DEVICE(std::size_t) {}),
        Status::kUnavailable, "device ParallelFor without a device");
    return;
  }
  ExpectStatus(made, Status::kOk, "device buffer");
  double* data = nullptr;
  ExpectStatus(d.HostData(&data), Status::kWrongSpace,
               "host access to device memory");
  ExpectStatus(imce::adr0012::ParallelFor(Space::kDevice, 4, {host_view},
                                          [] IMCE_HOST_DEVICE(std::size_t) {}),
               Status::kWrongSpace, "device ParallelFor on a host view");
  Buffer small;
  ExpectStatus(Buffer::Create(Space::kHost, 3, &small), Status::kOk,
               "host buffer");
  ExpectStatus(imce::adr0012::Copy(d, small), Status::kSizeMismatch,
               "copy between buffers of different sizes");
}

}  // namespace

int main(int argc, char** argv) {
  bool require_device = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--require-device") == 0) {
      require_device = true;
    } else {
      std::printf("FAIL unknown argument %s\n", argv[i]);
      return 2;
    }
  }
  const bool device = imce::adr0012::DeviceAvailable();
  std::printf("device available: %s\n", device ? "yes" : "no");
  if (require_device) {
    Expect(device, "a device is required and present");
  }
  for (const Space space : {Space::kHost, Space::kDevice}) {
    if (space == Space::kDevice && !device) {
      continue;
    }
    PrototypeA(space);
    PrototypeB(space);
    Reduction(space);
  }
  Rejections(device);
  std::printf("%d failure(s)\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
