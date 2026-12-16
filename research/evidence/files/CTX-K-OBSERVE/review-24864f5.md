SUBJECT: 6e43bb433d3f82e303b6e3962db834380046aa0a9f180201bda22425c55355b0

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

No blocking findings.

- Only records changed since `a995d0d`. The `kernels` diff is empty.
- All four configurations passed 287/287 tests, including tidy, format and SPDX. Each verbose log confirms all 14 norm and 10 sampling cases passed, alongside `no_exceptions` and warning-free Doxygen checks.
- All source hashes, tested inputs, claim specifications and prerequisite manifest hashes match HEAD. Both claims cite current passing evidence and satisfy A1 with independent references.

**Non-blocking:** Review 4’s documentation note at `norm.h:247–249` remains valid.

Read-only review. No configuration, compilation or tests were run.

VERDICT: accept
