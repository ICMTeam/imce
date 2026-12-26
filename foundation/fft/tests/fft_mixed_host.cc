// SPDX-License-Identifier: Apache-2.0
// The host-compiled translation unit of imce.foundation.fft.mixed.cuda
// (see fft_mixed.h): it instantiates the same transforms as
// cuda/fft_mixed.cu.
#include <cstddef>
#include <vector>

#include "fft_mixed.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/fft/fft.h"
#include "imce/foundation/fft/trig_transform.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_fft_test {
namespace {

template <class T>
Result<Array<T, 1>> HostArray(const std::vector<T>& values) {
  Result<Array<T, 1>> a = CreateArray<T>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(values.size())));
  if (a.ok()) {
    for (std::size_t i = 0; i < values.size(); ++i) {
      a->view()(static_cast<index_t>(i)) = values[i];
    }
  }
  return a;
}

template <class T>
std::vector<T> Values(const Array<T, 1>& a) {
  std::vector<T> v(static_cast<std::size_t>(a.size()));
  for (std::size_t i = 0; i < v.size(); ++i) {
    v[i] = a.view()(static_cast<index_t>(i));
  }
  return v;
}

}  // namespace

bool HostCompiledTransforms(const std::vector<Complex<double>>& x,
                            const std::vector<double>& r,
                            std::vector<Complex<double>>& fft,
                            std::vector<Complex<double>>& half,
                            std::vector<double>& dct) {
  const auto n = static_cast<index_t>(x.size());
  const auto m = static_cast<index_t>(r.size());
  Result<Array<Complex<double>, 1>> in = HostArray(x);
  Result<Array<double, 1>> real = HostArray(r);
  Result<Array<Complex<double>, 1>> out =
      CreateArray<Complex<double>>(MemorySpace::kHost, *MakeExtents(n));
  Result<Array<Complex<double>, 1>> h = CreateArray<Complex<double>>(
      MemorySpace::kHost, *MakeExtents((m / 2) + 1));
  Result<Array<double, 1>> d =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(m));
  if (!in.ok() || !real.ok() || !out.ok() || !h.ok() || !d.ok() ||
      !Fft<double, 1>(FftDirection::kForward, in->view(), out->view()).ok() ||
      !RealFft<double, 1>(real->view(), h->view()).ok() ||
      !TrigTransform<double, 1>(TrigKind::kDct2, real->view(), d->view())
           .ok()) {
    return false;
  }
  fft = Values(*out);
  half = Values(*h);
  dct = Values(*d);
  return true;
}

std::vector<ErrorCode> HostCompiledDeviceCodes(
    const ArrayView<Complex<double>, 1>& c, const ArrayView<double, 1>& r,
    const ArrayView<Complex<double>, 1>& half) {
  return {Fft<double, 1>(FftDirection::kForward, c, c).code(),
          RealFft<double, 1>(r, half).code(),
          InverseRealFft<double, 1>(half, r).code(),
          TrigTransform<double, 1>(TrigKind::kDct2, r, r).code()};
}

}  // namespace imce::internal_fft_test
