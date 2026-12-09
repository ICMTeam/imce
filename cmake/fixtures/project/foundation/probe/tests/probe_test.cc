// SPDX-License-Identifier: Apache-2.0
// The module's test is registered as imce.foundation.probe.probe and
// reaches the module's header through the generated umbrella of its layer.
#include "imce/foundation.h"

int main() { return FixtureProbe() == 7 ? 0 : 1; }
