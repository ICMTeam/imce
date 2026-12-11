SUBJECT: ac6def50b0c6c91f0fb01a175e9f14ffa78d438061da3913a706bd0ef6dd14a5

Reviewer: codex (codex exec --sandbox read-only, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

All four CTX-BUILD acceptance items hold at `919572e` with `foundation/prototypes/adr0012` present. The re-verification changed only CTX-BUILD research records. It weakened no test and changed no engine behavior.

- **A1 and A3.** All eight push and pull-request jobs passed configure, build, and test with GCC 15 and Clang 21 across both CPU presets. The format, tidy, SPDX, and warning fixtures require their expected diagnostics. With `-Werror` disabled, the warning fixture compiled and CTest exited 8 because the expected compilation failure disappeared. [CI results](<repo>/research/evidence/files/CTX-BUILD/actions-27.json) · [Warning control](<repo>/research/evidence/files/CTX-BUILD/werror-control-45.txt:59)
- **A2.** CMake 3.25.2 discovered and linked the nested prototype alongside all four layer libraries. All 78 selected layering tests passed, including the check of the actual target graph against the required downward layer order. [Layering log](<repo>/research/evidence/files/CTX-BUILD/layering-cmake-3.25-45.log:43)
- **A4.** I compared all 11 vendored files byte for byte with the distribution allowlist at upstream `asc-cmake` commit `8a7dcba`. `NOTICE` identifies the source, commit, version, licence, and destination. [Attribution](<repo>/NOTICE:25)

CI-28 closes review 43’s finding. Both `tested_inputs` and `tested_plain` contain the committed SHA-256 of `research/interfaces/execution.json`, and `CLM-BUILD-CHECKS` cites CI-28. The CI jobs ran at `d9d3292`. Every tested path has identical content at the reviewed HEAD. I verified the source hashes for all three replacement records and matched each to its earlier failure by command, configuration, and tested-path coverage. No CTX-BUILD claim has an unresolved failing result. [CI-28 record](<repo>/research/evidence/EVD-BUILD-CI-28.yaml:31) · [Claim citation](<repo>/research/claims/CLM-BUILD-CHECKS.yaml:69)

VERDICT: accept