// SPDX-License-Identifier: Apache-2.0
// imce.build.cuda.compat_inert: compiled by the host C++ compiler with
// imce_cuda12_glibc_compat.h force-included, as nvcc's final host pass and
// every CPU translation unit see it. Outside nvcc the header must change
// nothing: it defines no macro (imce.build.cuda.compat_inert also compares
// the macro listings), and glibc's sinpi, cospi and rsqrt (double and float)
// keep their names, types and values.
#include <features.h>
#include <math.h>

#include <cstdio>

#ifdef IMCE_CUDA12_GLIBC_COMPAT
#error "the compatibility header renamed glibc functions outside nvcc"
#endif
#ifdef IMCE_CMAKE_CUDA_IMCE_CUDA12_GLIBC_COMPAT_H_
#error "the compatibility header defined its include guard outside nvcc"
#endif
#if defined(sinpi) || defined(sinpif) || defined(cospi) || defined(cospif) || \
    defined(rsqrt) || defined(rsqrtf)
#error "a glibc function name is a macro outside nvcc"
#endif

int main() {
#if __GLIBC_PREREQ(2, 41)
  // The functions keep their names and types: each is addressable as a
  // function of its declared type.
  double (*const sinpi_of)(double) = &sinpi;
  float (*const sinpif_of)(float) = &sinpif;
  double (*const cospi_of)(double) = &cospi;
  float (*const cospif_of)(float) = &cospif;
  double (*const rsqrt_of)(double) = &rsqrt;
  float (*const rsqrtf_of)(float) = &rsqrtf;
  if (sinpi_of(0.5) != 1.0 || sinpif_of(0.5F) != 1.0F ||
      cospi_of(1.0) != -1.0 || cospif_of(1.0F) != -1.0F ||
      rsqrt_of(4.0) != 0.5 || rsqrtf_of(4.0F) != 0.5F) {
    std::printf("glibc functions changed through their addresses\n");
    return 1;
  }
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
