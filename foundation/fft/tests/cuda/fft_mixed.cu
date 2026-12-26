// SPDX-License-Identifier: Apache-2.0
// imce.foundation.fft.mixed.cuda (CTX-F-FFT, A1): a program whose nvcc
// translation unit (this file) and host-compiled translation unit
// (fft_mixed_host.cc) instantiate the same transforms of fft.h and
// trig_transform.h. The transforms of this file run on the device and
// agree with the host transforms of the other file within the tolerance of
// fft_test_support.h, and that file refuses device arrays with
// ErrorCode::kUnavailable: the two kinds of translation unit hold distinct
// entities (the inline namespaces of fft.h), so the linker cannot
// substitute one for the other. Exits with 0 when every check holds.
#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

#include "fft_mixed.h"
#include "imce/foundation.h"

namespace imce::internal_fft_test {
namespace {

template <class T>
Result<Array<T, 1>> DeviceArray(const std::vector<T>& values) {
  const auto n = static_cast<index_t>(values.size());
  Result<Array<T, 1>> host =
      CreateArray<T>(MemorySpace::kHost, *MakeExtents(n));
  Result<Array<T, 1>> device =
      CreateArray<T>(MemorySpace::kDevice, *MakeExtents(n));
  if (!host.ok() || !device.ok()) {
    return Status(ErrorCode::kAllocation, "allocation");
  }
  for (index_t i = 0; i < n; ++i) {
    host->view()(i) = values[static_cast<std::size_t>(i)];
  }
  const Status copied = Copy(*host, *device);
  if (!copied.ok()) {
    return copied;
  }
  return device;
}

template <class T>
std::vector<T> Fetch(const Array<T, 1>& device) {
  Result<Array<T, 1>> host =
      CreateArray<T>(MemorySpace::kHost, device.extents());
  std::vector<T> v;
  if (!host.ok() || !Copy(device, *host).ok()) {
    return v;
  }
  v.resize(static_cast<std::size_t>(host->size()));
  for (std::size_t i = 0; i < v.size(); ++i) {
    v[i] = host->view()(static_cast<index_t>(i));
  }
  return v;
}

double Distance(const std::vector<Complex<double>>& a,
                const std::vector<Complex<double>>& b) {
  double d = 0;
  double s = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    d += Norm(a[i] - b[i]);
    s += Norm(b[i]);
  }
  return std::sqrt(d / s);
}

double Distance(const std::vector<double>& a, const std::vector<double>& b) {
  double d = 0;
  double s = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    d += (a[i] - b[i]) * (a[i] - b[i]);
    s += b[i] * b[i];
  }
  return std::sqrt(d / s);
}

int Run() {
  // n = 74 (Bluestein) for the complex transform, 60 for the real ones.
  std::vector<Complex<double>> x(74);
  std::vector<double> r(60);
  for (std::size_t i = 0; i < x.size(); ++i) {
    x[i] = Complex<double>(std::sin(0.3 * static_cast<double>(i)),
                           std::cos(0.7 * static_cast<double>(i)));
  }
  for (std::size_t i = 0; i < r.size(); ++i) {
    r[i] = std::cos(0.11 * static_cast<double>(i * i));
  }
  std::vector<Complex<double>> fft;
  std::vector<Complex<double>> half;
  std::vector<double> dct;
  if (!HostCompiledTransforms(x, r, fft, half, dct)) {
    std::cout << "the host-compiled host transforms were refused\n";
    return 1;
  }
  Result<Array<Complex<double>, 1>> in = DeviceArray(x);
  Result<Array<double, 1>> real = DeviceArray(r);
  Result<Array<Complex<double>, 1>> out = DeviceArray(x);
  Result<Array<Complex<double>, 1>> h =
      DeviceArray(std::vector<Complex<double>>(31));
  Result<Array<double, 1>> d = DeviceArray(r);
  if (!in.ok() || !real.ok() || !out.ok() || !h.ok() || !d.ok()) {
    std::cout << "device arrays could not be made\n";
    return 1;
  }
  const Status s1 =
      Fft<double, 1>(FftDirection::kForward, in->view(), out->view());
  const Status s2 = RealFft<double, 1>(real->view(), h->view());
  const Status s3 =
      TrigTransform<double, 1>(TrigKind::kDct2, real->view(), d->view());
  if (!s1.ok() || !s2.ok() || !s3.ok()) {
    std::cout << "a device transform of the nvcc translation unit failed: "
              << s1.message() << s2.message() << s3.message() << "\n";
    return 1;
  }
  // Both are within 16 u (1 + log2 L) of the exact transform (L = 128 for
  // the Bluestein length 74, 60 and 122 for the others), so they differ by
  // at most twice that.
  const double u = std::ldexp(1.0, -53);
  const double a = Distance(Fetch(*out), fft);
  const double b = Distance(Fetch(*h), half);
  const double c = Distance(Fetch(*d), dct);
  if (!(a <= 2 * 16 * u * (1 + std::log2(128.0))) ||
      !(b <= 2 * 16 * u * (1 + std::log2(60.0))) ||
      !(c <= 2 * 16 * u * (1 + std::log2(122.0)))) {
    std::cout << "device and host transforms differ: " << a << " " << b << " "
              << c << "\n";
    return 1;
  }
  for (const ErrorCode code :
       HostCompiledDeviceCodes(in->view(), real->view(), h->view())) {
    if (code != ErrorCode::kUnavailable) {
      std::cout << "a host-compiled transform did not refuse the device: "
                << static_cast<int>(code) << "\n";
      return 1;
    }
  }
  std::cout << "mixed translation units: device transforms ran, the "
               "host-compiled ones refused the device\n";
  return 0;
}

}  // namespace
}  // namespace imce::internal_fft_test

int main() { return imce::internal_fft_test::Run(); }
