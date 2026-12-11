// SPDX-License-Identifier: Apache-2.0
// Fixture: a runtime copy whose name holds a digit.
void Copy2D(void* d, const void* s, int kind) {
  cudaMemcpy2D(d, 8, s, 8, 8, 1, kind);  // refused
}
