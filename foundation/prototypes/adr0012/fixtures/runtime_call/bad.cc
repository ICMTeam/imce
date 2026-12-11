// SPDX-License-Identifier: Apache-2.0
// Fixture: a runtime allocation call.
void Allocate(void** p) { cudaMalloc(p, 8); }  // refused
