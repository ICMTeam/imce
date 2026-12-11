// SPDX-License-Identifier: Apache-2.0
// Fixture: an include after a comment that follows a digit separator
// (formatting is off to the end of the file).
// clang-format off
constexpr int kLimit = 1'000; /* configuration
*/ #include <vector>  // refused
