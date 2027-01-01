SUBJECT: 050038c6f9511903a30b978ce3694afe530ff5807922f679890e224bfbf1119b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **The preset fixture breaks the existing layering check.** `tests/package/package_test.cmake:372–384` creates persistent symbolic links under `<build>/tests/package/work/view`. After `imce.package.presets` finishes, `imce.build.layering` rejects those links on the same build tree (`cmake/ImceCheckLayering.cmake:903–969`). Parallel execution can also expose them during the first round. Move the fixture under `<build>/cmake/tests/fixtures/package`, which the existing checker explicitly excludes, or construct a link-free view. Verify repeated and parallel runs without weakening the layering check.

2. **Two hardening test presets necessarily fail the layering check.** `cmake/package/presets.json:31,67–69` supplies `-fno-sanitize-recover=undefined` and `--coverage`. Neither matches the existing flag allowlist in `cmake/ImceCheckLayering.cmake:409–425`. Both test presets inherit `per-configuration`, which includes `imce.build.layering`. Consequently, `imce-ubsan` and `imce-coverage` fail their full test presets even when the instrumented code is correct. Use equivalent permitted flags, such as value-less `-fno-sanitize-recover` and verified separate coverage flags, and exercise the layering check with both configurations. Preserve the CTX-BUILD ownership restriction.

3. **The component projects do not use the claimed build type.** `tests/package/package_test.cmake:283–286` passes the compiler and Ninja but omits `CMAKE_BUILD_TYPE`. With the environment variable unset, a fresh Ninja component project normally has an empty build type in both Debug and Release rounds. This contradicts `research/claims/CLM-PACKAGE-INSTALL.yaml:17–20`. Pass `"-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"` to every component configure, or narrow the claim.

4. **The default-build component coverage is incomplete.** `tests/package/components/CMakeLists.txt:16` and `tests/package/package_test.cmake:259–272` never request or inspect `cublas`, `cusolver` or `cusparse`. Removing those names from `_imce_known` would leave all 13 cases passing while reporting these supported optional components as unknown. The claim at `research/claims/CLM-PACKAGE-INSTALL.yaml:31–36` says the tests demonstrate their absence. Add default-build requests covering every provider and distinguish known-but-unbuilt providers from unknown names. This requires no CUDA toolchain.

5. **The preset check cannot establish the claimed preset definitions.** `tests/package/package_test.cmake:387–406` searches the combined listing for each name once and checks six configure-cache entries. Deleting all seven build and test presets, or removing the CUDA provider settings, still satisfies those checks. This leaves the configure/build/test definitions and CUDA settings in `research/claims/CLM-PACKAGE-PRESETS.yaml:6–19` insufficiently tested. Check each preset category separately and validate the claimed inheritance, configure associations, provider settings, linker flags and sanitizer environments against independently stated expectations. Static checks suffice for the deferred CUDA configuration.

6. **Required component names that CMake interprets as false lose their diagnostic.** `cmake/package/IMCEConfig.cmake.in:41–48` tests the contents of `_imce_unknown` as a boolean. With `find_package(IMCE COMPONENTS OFF)`, the unknown list contains `OFF`, so the diagnostic branch is skipped. `check_required_components` eventually sets `IMCE_FOUND` false without the promised message naming the component (`research/interfaces/package.json:34`). Test list lengths explicitly and add a refusal case for `OFF` or a name ending in `-NOTFOUND`.

## Non-blocking findings

- `cmake/package/ImcePackage.cmake:14`, `research/interfaces/package.json:6` and `research/claims/CLM-PACKAGE-INSTALL.yaml:12` incorrectly attribute the project-specific include variable to CMake 3.15. [CMake 3.12 already documented it](https://cmake.org/cmake/help/v3.12/command/project.html). The repository's 3.25 minimum makes this immaterial to the recorded environment.
- The opt-in installation route and deferred CUDA execution are consistent with the supplied lead decision and disclosed limitations. The baseline files contain 159 headers and 461 distinct symbols. Their removal-only semantics match the stated scope.
- The committed diff stays within the declared outputs and node records. No existing test was edited. Both claims remain proposed, with remote results and the integration result covering `cmake` still due before glue.

Reviewed committed HEAD `40c2ffeb56fb` by inspection. No project build or CTest execution was performed.

VERDICT: return
