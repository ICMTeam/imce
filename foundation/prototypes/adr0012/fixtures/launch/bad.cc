// SPDX-License-Identifier: Apache-2.0
// Fixture: upper-layer code with launch syntax (must be refused).
void Launch() { Kernel<<<1, 1>>>(); }
