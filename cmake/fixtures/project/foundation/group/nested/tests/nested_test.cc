// SPDX-License-Identifier: Apache-2.0
// A module two levels below its layer is registered as
// imce.foundation.nested and its source is part of IMCE::foundation.
int FixtureNested();

int main() { return FixtureNested() == 5 ? 0 : 1; }
