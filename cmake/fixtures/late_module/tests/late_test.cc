// SPDX-License-Identifier: Apache-2.0
// Registered as imce.kernels.late.late once the module is discovered. It
// reaches a header that was added to an existing module after configuration
// through the regenerated foundation umbrella.
#include "imce/foundation.h"

int main() { return FixtureNested() == 5 ? 0 : 1; }
