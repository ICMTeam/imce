// SPDX-License-Identifier: Apache-2.0
// Fixture: an include after a raw string holding a comment opener.
constexpr auto kFilter = R"({"glob":"data/*.csv"})";
#include <driver_types.h>  // refused
