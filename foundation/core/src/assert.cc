// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:src/core/contracts.cc
#include "imce/foundation/core/assert.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace imce {

void AssertionFailure(const char* expression, const char* file, int line,
                      std::string_view message) noexcept {
  std::fputs("IMCE assertion failed: ", stderr);
  std::fputs(expression == nullptr ? "<unknown expression>" : expression,
             stderr);
  std::fputs(" at ", stderr);
  std::fputs(file == nullptr ? "<unknown file>" : file, stderr);
  std::fprintf(stderr, ":%d", line);
  if (!message.empty()) {
    std::fputs(": ", stderr);
    std::fwrite(message.data(), 1, message.size(), stderr);
  }
  std::fputc('\n', stderr);
  std::fflush(stderr);
  std::abort();
}

}  // namespace imce
