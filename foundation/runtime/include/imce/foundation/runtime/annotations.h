// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The portable annotation for functions that run on the host and on
 *   the device (ADR 0012 item 2).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_ANNOTATIONS_H_
#define IMCE_FOUNDATION_RUNTIME_ANNOTATIONS_H_

#ifdef __CUDACC__
#define IMCE_HOST_DEVICE __host__ __device__
#else
/**
 * @brief Marks a function or lambda callable on the host and, when the
 *   translation unit is compiled by the device compiler, on the device.
 *
 * It expands to `__host__ __device__` under the device compiler and to
 * nothing otherwise. Layers above foundation write device-callable code
 * only with this annotation, through ParallelFor and ParallelReduce.
 * @ingroup imce_foundation
 */
#define IMCE_HOST_DEVICE
#endif

#endif  // IMCE_FOUNDATION_RUNTIME_ANNOTATIONS_H_
