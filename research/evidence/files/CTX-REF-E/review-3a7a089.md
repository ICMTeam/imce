SUBJECT: 12bc92c7d62eaa97084f400f8813418702654d3c06947699f0149fe0d9d3ef00

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| Stored-value agreement | Fixed | Separate working and stored comparisons remain intact. |
| Torsion independence | Fixed | The separately implemented four-sided expansion detects the previous harmonic counterexample. |
| Sod independence | Fixed | Independent physical relations and fan residuals remain intact. |
| Landau convergence | Fixed | Iteration exhaustion raises an exception and both dispersion residuals remain. |
| BGK pointwise residual | Fixed | The equation-based comparison remains intact. |
| Reference inventory | Fixed | `SPEC` retains the required inventory and accuracy assignments. |
| Byte and directory checks | Fixed | Complete byte and directory comparisons remain. |
| Interface digest and types | Fixed | Digest recomputation and recursive typed equality remain. |
| Shared-primitive mutation | Fixed | Both previous mutations remain. |
| Toro citation | Fixed | Table 4.3 remains cited. |
| Primitive citations | Fixed | Published precision remains correctly attributed. |
| Milne, Landau, pendulum and H citations | Fixed | Specific sources remain. |
| Accuracy scope and Landau precision | Fixed | Decimal accuracy and working precision remain distinguished. |
| Unterminated checksum record | Fixed | Canonical byte equality rejects the appended record after interface refresh. |
| Landau wrong-formula mutation | Fixed | Branch, prefactor, quadrature and early-stop mutations remain. |
| Primitive regression sensitivity | Open, non-blocking | Standalone erf and Bessel comparisons remain at ten decimal places. |
| Prothero–Robinson initial condition | Fixed | The residual now evaluates the same function that generates the reference values. |
| Binary64 conversion | Fixed | Conversion starts from the formatted decimal. |

## New findings

No new blocking defects found.

## Verification of the two previous blockers

**Prothero–Robinson.** `benchmarks/references/extended/reference_e.py:350–365` defines `y` once per lambda and evaluates `y(D(0))` directly. The doubled-transient mutation at `mutation_test.py:154–156` therefore produces an absolute initial-condition residual of 1 for both lambda values, exceeding the `1e-50` tolerance. The named cross-check incorporates that residual at `reference_e.py:1770–1775`.

**Torsion.** `reference_e.py:579–624` independently implements the four-sided expansion. The particular solution satisfies \(-\Delta q=1\), and the harmonic correction has the required boundary coefficients \(2/(\pi^3n^3)\) for odd \(n\). The stopping criterion controls both coordinate contributions at every stored interior point.

The symmetric harmonic mutation at `mutation_test.py:223–227` changes only the primary evaluator. Its displacement of \(0.0003363072\) at \((0.2,0.6)\) exceeds the agreement tolerance by many orders of magnitude. The existing Laplacian and boundary residuals remain, and the unsupported assertion about determining the harmonic part has been removed.

## Non-blocking observation

`reference_e.py:1713–1715` retains ten-decimal-place standalone erf and Bessel comparisons. Higher-precision independently sourced constants would improve regression sensitivity. The present checks satisfy the stated printed-digit claim.

## Scope and evidence

The incremental range contains the round-three evidence commit `7104e45d55dd` and corrective commit `3a7a08907522`. Changes stay within the permitted outputs and node records. All eighteen entries covering the nine A1 classes remain represented. No test weakening, new dependency, layer violation or engine-invariant violation was found.

The round-three evidence hashes agree with their sources. `EVD-REFE-MUTATION-3` correctly records the doubled-transient failure.

`EVD-REFE-CHECK-4` matches the requested HEAD and subject. Its raw output hash, all four reference-file hashes, the interface hash and the independently recomputed directory digest agree. The recorded check passes, including both corrected entries.

The round-four mutation output was still empty when inspected, and no completed round-four digest record was available. Resolution of the recorded mutation failure remains subject to the repository's evidence requirements before gluing.

I reviewed the committed diff, commit messages, brief, code, tests and available records without modifying files, building the project, running ctest or executing the repository test scripts.

VERDICT: accept
