// SPDX-License-Identifier: Apache-2.0
// imce.foundation.random.fill_mixed.cuda (CTX-F-RANDOM, A2): a program
// whose nvcc translation unit (this file) and host-compiled translation
// unit (fill_mixed_host.cc) instantiate the same fills of fill.h. The fills
// of this file run on the device and give the bits of the host fills of
// the other file, which refuses the device with ErrorCode::kUnavailable:
// the two kinds of translation unit hold distinct entities (fill.h's
// inline namespaces), so the linker cannot substitute one for the other.
// Exits with 0 when every check holds.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include "fill_mixed.h"
#include "imce/foundation.h"

namespace imce::internal_random_test {
namespace {

template <class U, class Fill>
bool DeviceFill(index_t n, std::vector<U>& out, Fill fill) {
  Result<Array<U, 1>> device =
      CreateArray<U>(MemorySpace::kDevice, *MakeExtents(n));
  Result<Array<U, 1>> host =
      CreateArray<U>(MemorySpace::kHost, *MakeExtents(n));
  if (!device.ok() || !host.ok() || !fill(device->view()).ok() ||
      !Fence(MemorySpace::kDevice).ok() || !Copy(*device, *host).ok()) {
    return false;
  }
  out.resize(static_cast<std::size_t>(n));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = host->view()(static_cast<index_t>(i));
  }
  return true;
}

template <class U>
bool SameBits(const std::vector<U>& a, const std::vector<U>& b) {
  return a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(U)) == 0;
}

int Run() {
  constexpr index_t kElements = 100003;
  const Philox4x32 engine(PhiloxKey{{3, 4}},
                          PhiloxCounter{{0xfffffff0U, 0xffffffffU, 0, 0}});
  std::vector<std::uint32_t> host_bits;
  std::vector<float> host_floats;
  std::vector<double> host_doubles;
  if (!HostCompiledFills(engine, kElements, host_bits, host_floats,
                         host_doubles)) {
    std::cout << "the host-compiled host fills were refused\n";
    return 1;
  }
  std::vector<std::uint32_t> bits;
  std::vector<float> floats;
  std::vector<double> doubles;
  const bool filled =
      DeviceFill(kElements, bits,
                 [&](const auto& v) { return FillBits(engine, v); }) &&
      DeviceFill(
          kElements, floats,
          [&](const auto& v) { return FillUniform<float>(engine, v); }) &&
      DeviceFill(kElements, doubles,
                 [&](const auto& v) { return FillUniform<double>(engine, v); });
  if (!filled) {
    std::cout << "a device fill of the nvcc translation unit failed\n";
    return 1;
  }
  if (!SameBits(bits, host_bits) || !SameBits(floats, host_floats) ||
      !SameBits(doubles, host_doubles)) {
    std::cout << "device and host fills differ\n";
    return 1;
  }
  Result<Array<std::uint32_t, 1>> b =
      CreateArray<std::uint32_t>(MemorySpace::kDevice, *MakeExtents(4));
  Result<Array<float, 1>> f =
      CreateArray<float>(MemorySpace::kDevice, *MakeExtents(4));
  Result<Array<double, 1>> d =
      CreateArray<double>(MemorySpace::kDevice, *MakeExtents(4));
  if (!b.ok() || !f.ok() || !d.ok()) {
    return 1;
  }
  for (const ErrorCode code :
       HostCompiledDeviceCodes(engine, b->view(), f->view(), d->view())) {
    if (code != ErrorCode::kUnavailable) {
      std::cout << "the host-compiled fill did not refuse the device\n";
      return 1;
    }
  }
  std::cout << "fill_mixed: " << kElements
            << " elements of bits, float and double identical; the "
               "host-compiled fills refuse the device\n";
  return 0;
}

}  // namespace
}  // namespace imce::internal_random_test

int main() { return imce::internal_random_test::Run(); }
