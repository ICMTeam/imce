// SPDX-License-Identifier: Apache-2.0
// Fixture: #import counts, and so does a directive under #if 0 (conditional
// compilation is not evaluated).
// clang-format off
#if 0
#import <imce/kernels/layer.h>
#endif
