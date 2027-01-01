// SPDX-License-Identifier: Apache-2.0
// imce.build.cuda.compat_inert: compiled by the host C++ compiler with
// imce_cuda12_glibc_compat.h force-included, as nvcc's final host pass and
// every CPU translation unit see it. Outside nvcc the header must change
// nothing: glibc's sinpi, cospi and rsqrt keep their names and values.
#include <features.h>
#include <math.h>

#include <cstdio>

#ifdef IMCE_CUDA12_GLIBC_COMPAT
#error "the compatibility header renamed glibc functions outside nvcc"
#endif

int main() {
#if __GLIBC_PREREQ(2, 41)
  const double s = sinpi(0.5);    // exactly 1
  const double c = cospi(1.0);    // exactly -1
  const double r = rsqrt(4.0);    // exactly 0.5
  const float sf = sinpif(0.5F);  // exactly 1
  if (s != 1.0 || c != -1.0 || r != 0.5 || sf != 1.0F) {
    std::printf("glibc functions changed: %g %g %g %g\n", s, c, r,
                static_cast<double>(sf));
    return 1;
  }
  std::printf("compat header inert: sinpi 1 cospi -1 rsqrt 0.5 (glibc %d.%d)\n",
              __GLIBC__, __GLIBC_MINOR__);
#else
  std::printf(
      "compat header inert: glibc %d.%d has no sinpi (nothing to rename)\n",
      __GLIBC__, __GLIBC_MINOR__);
#endif
  return 0;
}
