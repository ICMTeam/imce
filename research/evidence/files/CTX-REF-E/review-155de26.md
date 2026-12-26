SUBJECT: 4055329e3b4f8f2300f2eaa6347c4ae3b32a421b8e4e9e806a6569b9e869fef2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| Stored-value agreement | Fixed | Separate working and stored comparisons remain intact. |
| Torsion independence | Open | Boundary samples catch the constant offset, but a symmetric harmonic perturbation still passes every check. |
| Sod independence | Fixed | Independent relations and residuals remain intact. |
| Landau convergence | Fixed | Exhaustion still raises an exception and both dispersion residuals remain. |
| BGK pointwise residual | Fixed | The equation-based comparison remains intact. |
| Reference inventory | Fixed | `SPEC` retains the required inventory and accuracy assignments. |
| Byte and directory checks | Fixed | Complete byte and directory comparisons remain. |
| Interface digest and types | Fixed | Digest recomputation and recursive typed equality remain. |
| Shared-primitive mutation | Fixed | Both previous mutations remain. |
| Toro citation | Fixed | Table 4.3 remains cited. |
| Primitive citations | Fixed | Published precision remains correctly attributed. |
| Milne, Landau, pendulum and H citations | Fixed | Specific sources remain. |
| Accuracy scope and Landau precision | Fixed | Decimal accuracy and working precision remain distinguished. |
| Unterminated checksum record | Fixed | Canonical byte equality rejects the appended record even after interface refresh. |
| Landau wrong-formula mutation | Fixed | The branch and prefactor mutations supplement the retained quadrature and early-stop cases. |
| Primitive regression sensitivity | Open, non-blocking | The standalone comparisons remain at ten decimal places. |
| Prothero–Robinson initial condition | Open, blocking | The newly claimed residual evaluates a duplicate expression. The doubled-transient mutation escapes the named check. |
| Binary64 conversion | Fixed | Conversion now starts from the formatted decimal. |

## Blocking findings

File references below are under `benchmarks/references/extended/` unless otherwise indicated.

### 1. The Prothero–Robinson initial-condition check bypasses the function being tested

`reference_e.py:356–365`, `mutation_test.py:153–155`, `research/claims/CLM-REFE-REFERENCES.yaml:25,40–41`

The new mutation changes `y(s)` to return `sin(s) + 2 * (lam * s).exp()`. This function still satisfies the differential equation, so the central-difference comparison continues to agree within tolerance.

Line 365 independently reconstructs the original expression at zero. It therefore reports zero residual for both lambda values even though the mutated function has `y(0) = 2`. The mutation requires `cross-check:stiff-prothero-robinson` to fail, which the changed calculation does not establish. An interface mismatch cannot satisfy that requirement.

**Fix:** Define `y` once inside the lambda loop, before the time loop, and compute `y(D(0)) - D(par["y0"])`. Retain the doubled-transient mutation and require the named cross-check failure.

### 2. The torsion boundary samples do not fix the harmonic part

`reference_e.py:576–601`, `expected.json:381`

The new boundary residuals address the previous constant-offset example. The stronger assertion that they fix the harmonic part remains false.

For a concrete counterexample, add the following term to the returned torsion solution, using decimal arithmetic:

\[
a=4x-2,\qquad b=4y-2,
\]
\[
H(x,y)=10^{-4}ab(3a^4-10a^2b^2+3b^4-11).
\]

This polynomial has the following properties.

- It is symmetric under exchanging \(x\) and \(y\), so the transposed comparison cancels it.
- Its Laplacian vanishes. The central-difference truncation error at the stated step remains below the residual tolerance.
- It vanishes at all six new boundary samples, where \(a=\pm2\) and \(b\in\{-1,0,1\}\).
- At the stored point \((0.2,0.6)\), it changes the reference by \(0.0003363072\). It also violates the zero boundary condition away from the sampled locations.

Regeneration and interface refresh preserve agreement despite the incorrect reference. This directly contradicts the stated determination of the harmonic part and leaves the claimed independent torsion comparison insufficient.

**Fix:** Compare the stored interior values against an independently implemented evaluation of the square's Dirichlet solution, such as a separately derived Green-function or heat-kernel calculation with controlled truncation. Retain the residuals and add a symmetric harmonic perturbation mutation.

## Non-blocking observation

`reference_e.py:1691–1693` retains the ten-place standalone erf and Bessel comparisons. The earlier recommendation to supplement these with independently supported higher-precision constants remains applicable.

## Scope and evidence

The incremental range contains the round-two evidence commit and the corrective implementation commit. Changes remain within the permitted outputs and node records. All nine A1 classes remain represented. I found no new dependency, layer or engine-invariant violation.

`EVD-REFE-CHECK-3` matches the requested HEAD and subject. Its raw output hash, the four reference-file hashes, the interface hash and the independently recomputed directory digest agree. The round-three mutation output was empty when inspected, and no completed round-three mutation or digest record was available. Round-two records bind the previous subject.

I reviewed the committed diff, commit messages, brief, code, tests and available records without modifying files, building the project, running ctest or executing the repository test scripts.

VERDICT: return
