SUBJECT: 20ae75a078049875a17a0902c2435939ca52dcb586884f1f71a129685b1904d1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**No blocking findings.** All six findings from review 1 and both findings from review 2 are resolved. The overlap tests now reach the intended checks, and the three-unknown and diverging cases independently count callback invocations.

Both proposed claims satisfy their acceptance items on inspection. Dense elimination, pivoting, back substitution, workspace allocation, Newton convergence, failure preservation and R10 accounting are sound. Scope and layer dependencies comply. No existing test was weakened. The analyzer guard preserves the moved-from test in ordinary builds.

**Non-blocking**

- `research/claims/CLM-ALGEBRA-NEWTON.yaml:11–12` — Clarify the parenthetical by writing \(e_{k+1}=e_k^2/(2x_k)\) explicitly. The ratio is \(1/(2x_k)\).
- `kernels/algebra/tests/newton_test.cc:265–282` — Choose a relative tolerance that distinguishes scaled from unscaled stopping thresholds, such as `1e-4`.
- `dense.h:41–42`, `newton.h:126–158` and numerical tests — Complete public Doxygen groups and name tolerance constants with their justification under CODING_STANDARD §3.11.

Read-only code review of `e6c4eb5`. No configuration, build or tests were run. Recorded test and integration evidence remains pending.

VERDICT: accept
