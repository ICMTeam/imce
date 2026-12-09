// SPDX-License-Identifier: Apache-2.0
// Fixture: a header-only violation (implicit integer-to-bool conversion),
// under a directory the .clang-tidy header filter covers.
#ifndef IMCE_FIXTURE_TIDY_BAD_H_
#define IMCE_FIXTURE_TIDY_BAD_H_

inline bool IsSet(int flags) { return flags; }

#endif  // IMCE_FIXTURE_TIDY_BAD_H_
