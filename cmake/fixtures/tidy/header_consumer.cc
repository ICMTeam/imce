// SPDX-License-Identifier: Apache-2.0
// Fixture: a clean source whose only fault is in the header it includes.
#include "foundation/bad.h"

int main() { return IsSet(0) ? 1 : 0; }
