// SPDX-License-Identifier: Apache-2.0
// Fixture: upper-layer code that calls the CUDA runtime (must be refused).
void Allocate(void** p) { cudaMalloc(p, 8); }
