// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Fixture of imce.foundation.core.docs_mutant: one documented and one
 *   undocumented declaration, which Doxygen must report.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_CORE_TESTS_FIXTURES_UNDOCUMENTED_UNDOCUMENTED_H_
#define IMCE_FOUNDATION_CORE_TESTS_FIXTURES_UNDOCUMENTED_UNDOCUMENTED_H_

namespace imce {

/**
 * @brief A documented function.
 * @return 1.
 * @ingroup imce_foundation
 */
int Documented();

int Undocumented();

}  // namespace imce

#endif  // IMCE_FOUNDATION_CORE_TESTS_FIXTURES_UNDOCUMENTED_UNDOCUMENTED_H_
