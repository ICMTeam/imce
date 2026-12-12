// SPDX-License-Identifier: Apache-2.0
// Control: directives that are not upward, and upward text that is no
// directive. The check must pass and count three directives.
// clang-format off
#include <cstddef>
#include "imce/foundation/layer.h"
// #include <imce/engine/layer.h>
/*
#include <imce/kernels/layer.h>
*/
const char* s = "#include <imce/solvers/layer.h>";
const char* r = R"x(
#include <imce/engine.h>
)x";
#include "../include/imce/foundation/b.h"
