// SPDX-License-Identifier: Apache-2.0
// Fixture: an include after the end of a multi-line comment.
// clang-format off
/* a comment
   that ends here */ #include <vector_types.h>  // refused
// clang-format on
