// SPDX-License-Identifier: Apache-2.0
// Compatibility of the CUDA 12 math headers with glibc 2.41 or later
// (CTX-BUILD, M1 layer-end change). glibc 2.41 declares sinpi, cospi and
// rsqrt (double and float) in <math.h> with noexcept in C++; CUDA 12's
// crt/math_functions.h declares the same functions without it, and nvcc
// stops at the conflict. The CUDA build force-includes this header into
// every CUDA translation unit (-Xcompiler=-include, before nvcc's own
// cuda_runtime.h). In nvcc's preprocessing passes only (__CUDACC__ with
// CUDA 12 and glibc 2.41 or later), glibc's six declarations take other
// names, with the __DECL_SIMD_ macros of every suffix glibc spells; CUDA's
// declarations are then the only ones of these names. Everywhere else
// (host compilers, the final host compilation of nvcc's output, which has
// no __CUDACC__) the header does nothing and defines nothing, its include
// guard included (the guard lies inside the nvcc condition).
#if defined(__CUDACC__) && defined(__CUDACC_VER_MAJOR__) && \
    __CUDACC_VER_MAJOR__ == 12
#ifndef IMCE_CMAKE_CUDA_IMCE_CUDA12_GLIBC_COMPAT_H_
#define IMCE_CMAKE_CUDA_IMCE_CUDA12_GLIBC_COMPAT_H_
#include <features.h>
#if __GLIBC_PREREQ(2, 41)
#define IMCE_CUDA12_GLIBC_COMPAT 1
#define sinpi __imce_glibc_sinpi
#define sinpif __imce_glibc_sinpif
#define cospi __imce_glibc_cospi
#define cospif __imce_glibc_cospif
#define rsqrt __imce_glibc_rsqrt
#define rsqrtf __imce_glibc_rsqrtf
#define __DECL_SIMD___imce_glibc_sinpi
#define __DECL_SIMD___imce_glibc_sinpif
#define __DECL_SIMD___imce_glibc_sinpil
#define __DECL_SIMD___imce_glibc_sinpif16
#define __DECL_SIMD___imce_glibc_sinpif32
#define __DECL_SIMD___imce_glibc_sinpif64
#define __DECL_SIMD___imce_glibc_sinpif128
#define __DECL_SIMD___imce_glibc_sinpif32x
#define __DECL_SIMD___imce_glibc_sinpif64x
#define __DECL_SIMD___imce_glibc_sinpif128x
#define __DECL_SIMD___imce_glibc_cospi
#define __DECL_SIMD___imce_glibc_cospif
#define __DECL_SIMD___imce_glibc_cospil
#define __DECL_SIMD___imce_glibc_cospif16
#define __DECL_SIMD___imce_glibc_cospif32
#define __DECL_SIMD___imce_glibc_cospif64
#define __DECL_SIMD___imce_glibc_cospif128
#define __DECL_SIMD___imce_glibc_cospif32x
#define __DECL_SIMD___imce_glibc_cospif64x
#define __DECL_SIMD___imce_glibc_cospif128x
#define __DECL_SIMD___imce_glibc_rsqrt
#define __DECL_SIMD___imce_glibc_rsqrtf
#define __DECL_SIMD___imce_glibc_rsqrtl
#define __DECL_SIMD___imce_glibc_rsqrtf16
#define __DECL_SIMD___imce_glibc_rsqrtf32
#define __DECL_SIMD___imce_glibc_rsqrtf64
#define __DECL_SIMD___imce_glibc_rsqrtf128
#define __DECL_SIMD___imce_glibc_rsqrtf32x
#define __DECL_SIMD___imce_glibc_rsqrtf64x
#define __DECL_SIMD___imce_glibc_rsqrtf128x
#include <math.h>
#undef sinpi
#undef sinpif
#undef cospi
#undef cospif
#undef rsqrt
#undef rsqrtf
#endif  // __GLIBC_PREREQ(2, 41)
#endif  // IMCE_CMAKE_CUDA_IMCE_CUDA12_GLIBC_COMPAT_H_
#endif  // __CUDACC__ with CUDA 12
