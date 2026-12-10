// SPDX-License-Identifier: Apache-2.0
// Fixture: upper-layer code that calls a CUDA runtime function whose name
// holds a digit (must be refused).
void Copy2D(void* d, const void* s) {
  cudaMemcpy2D(d, 8, s, 8, 8, 1, cudaMemcpyDefault);
}
