SUBJECT: 743cfcac5c92f47cc12ed1e17d74827f48890a6e7c1cd256af607ac1e452b004

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Both previous blocking findings are fixed.** The allowance comparison now requires exact equality, and the effective-solution check independently evaluates the formulas using identical floating-point expressions.

**Blocking**

1. `benchmarks/references/B/mutation_test.py:56–64`, `research/claims/CLM-REFB-FLUX.yaml:26–27`, `research/claims/CLM-REFB-MODEL.yaml:18–19` — Both claims say “every checksum refreshed,” but `refresh_sums()` leaves the interface’s directory SHA-256 unchanged. For example, after the `u_eps[33] + 5e-15` mutation, the interface retains `f91398ed…` while the recomputed directory digest is `90086956…`. All four refreshed mutations exhibit this discrepancy. Narrow both claims and the mutation docstrings to “every file checksum refreshed,” or refresh the directory digest as well. This is a claim accuracy defect. Independently refreshing the directory digest produced identical numerical failures.

**Non-blocking**

- The reference check passed. The baseline and all 16 mutations passed when replayed in memory.
- The `5e-15` solution mutation failed solely at `A1-allowance-1/4`. Both `5e-18` effective-value mutations failed solely at `A2-effective-1/4`.
- The inaccurate `small_tamper` docstring is gone.
- The committed directory digest and previous review record are sound. Acceptance coverage, independence, change scope, layer rules and engine invariants hold. No test was weakened.

VERDICT: return
