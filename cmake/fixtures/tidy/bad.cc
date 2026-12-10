// SPDX-License-Identifier: Apache-2.0
// Fixture: deliberately converts an integer to bool implicitly; clang-tidy
// (readability-implicit-bool-conversion) must reject it.

bool IsSet(int flags) { return flags; }
