// SPDX-License-Identifier: Apache-2.0
// Fixture: a digit separator is no character literal, so the /* in the
// string below opens no comment and the directive after it counts.
// clang-format off
int x = 1'000; const char* s = "it's /* no comment";
#include <imce/kernels/layer.h>
int y = 2;  // */
