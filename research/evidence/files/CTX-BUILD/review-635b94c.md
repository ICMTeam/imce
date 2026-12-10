SUBJECT: 4360e940d3ea3caa9f4adcc2c728e578756b7ade6b1c0ba09d136b368ce34fa7

Reviewer: codex (codex exec --sandbox read-only, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

**One evidence defect requires return.** The four round-46 CPU preset records and `EVD-BUILD-CI-29` omit `docs/decisions/0012-hybrid-execution.md` from both `tested_inputs` and `tested_plain`. Every full CPU run executes `interface_matches`, which reads that file. I verified that the check passes with the committed ADR and fails when only decision item 3 changes in memory. An ADR-only edit can therefore turn CI red while `CI-29` still counts as resolving `CI-6`. Re-run the five affected results with the ADR included in `--tested`, then update the claim citations. [Test registration](<repo>/foundation/prototypes/adr0012/CMakeLists.txt:70) · [CI record](<repo>/research/evidence/EVD-BUILD-CI-29.yaml:31) · [Freshness rule](<repo>/docs/OS.md:95)

The recorded runs support A1–A4 at `635b94c`:

- **A1 and A3.** GCC 15 and Clang 21 each passed all 113 tests in debug and release. All eight push and pull-request CI jobs passed at `8a243df`. The negative fixtures require the expected diagnostics. With `-Werror` disabled, the warning fixture compiled and CTest exited 8 because the expected compilation failure disappeared.
- **A2.** Both CMake 3.25.2 runs passed all 78 selected layering checks. The full suites also passed the four layer link probes and the module-discovery fixtures.
- **A4.** I matched all 11 vendored files byte for byte against the pinned upstream distribution at `8a7dcba` and verified its attribution in `NOTICE`.

All ten new source hashes and their declared CTX-OS manifest bindings match. The round-47 reruns match the commands and configurations of the earlier layering and warning-control failures. The committed range `580d736..635b94c` changed only CTX-BUILD research records and left the tests, layer rules, and engine behavior intact.

VERDICT: return