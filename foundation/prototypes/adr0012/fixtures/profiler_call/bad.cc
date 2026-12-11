// SPDX-License-Identifier: Apache-2.0
// Fixture: a profiler interface call.
int Version(unsigned* v) { return cuptiGetVersion(v); }  // refused
