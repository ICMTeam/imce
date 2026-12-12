SUBJECT: 53076abad72cee723ab87b71bed9cd8490fbee21672f846e96ae5b1e2d6f4072

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Two historical failures remain unresolved at `cec63d5` and prevent three claims from being sealed. I confirmed both with the repository’s read-only `unresolved_failures` check. `context blockers` reports the stale seals first and does not reach that check for those claims.

1. **A1 and A2 — `research/claims/CLM-BUILD-PRESETS.yaml:18` and `research/claims/CLM-BUILD-LAYERS.yaml:74`.** Neither claim statement requires a run specifically on CMake 3.25.2. The evidence history does: `EVD-BUILD-CMAKE325-26` recorded three layering failures on that version, and its matching pass, `EVD-BUILD-CMAKE325-100`, became stale when CTX-OS was re-glued. All four current suites pass, but sealing either claim still encounters `EVD-BUILD-CMAKE325-26`. Run the layering suite on CMake 3.25.2 and record a current pass supporting both claims with the historical command, `cmake-3.25.2` config, and every tested path named by the failure.
2. **A3 — `research/evidence/EVD-BUILD-CI-52.yaml:7`.** Run `48986340633` is a valid passing manual dispatch. The earlier failure `EVD-BUILD-CI-6` records the push-and-pull-request matrix under a different command, and its matching pass, `EVD-BUILD-CI-51`, is stale. Sealing `CLM-BUILD-CHECKS` therefore still encounters `EVD-BUILD-CI-6`. Record passing pull-request and push-to-main matrix results on the current tested content under the historical command and `cpu-matrix` config, covering every path named by the failure. Keep CI-52 as evidence of the manual run.

All eight cited records pass and match their result-file SHA-256 hashes, tested inputs, claim specifications, and prerequisite manifest. GCC 15.2.0 and Clang 21.1.8 each passed **212/212** locally under both presets, including all 78 layering tests and the incremental module-discovery fixture. Each CI job passed **210/210**. The job logs account for the difference exactly: Doxygen was absent, so the two optional CTX-F-CORE documentation tests were unregistered. Every CTX-BUILD test ran. Both `-Werror` controls produced the unused-variable warning and CTest exit 8 when the fixture unexpectedly compiled. All 11 vendored files match the pinned upstream blobs byte for byte, and `NOTICE` identifies their source, commit, and license.

The re-verification commits changed only CTX-BUILD records. The output diff since `c4f9c5c` is confined to `foundation/core`, owned by CTX-F-CORE. No CTX-BUILD test was weakened. `tools/imce-os validate` passed.

VERDICT: return
