SUBJECT: 52fd67974d065f64b5be7665284f5309c16f8843432aa4eeaee3e45c0d853c83

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**The previous blocking finding is fixed.** Both claims accurately distinguish refreshed file checksums from the unchanged directory digest. The earlier exact-equality fixes remain effective. No new blocking defect was found.

**Verification**

- The reference check passed for all three periods. Independent Simpson quadrature confirmed the stored solutions and means within `1e-15`.
- The baseline and all 16 mutations passed when replayed in memory. All four refreshed mutations had correct file checksums and retained the original directory digest.
- The `5e-15` perturbation failed solely at `A1-allowance-1/4`. Both `5e-18` perturbations failed solely at `A2-effective-1/4`.
- The committed directory digest and evidence records through `80bc64c` are sound. Acceptance coverage, independence, change scope, layer rules and engine invariants hold. No test was weakened.

**Non-blocking**

`benchmarks/references/B/mutation_test.py:58` still says “only the tampered value is wrong.” Qualifying this as applying to the script’s checks would remove any ambiguity about the deliberately unchanged directory digest. The revised claims and `tamper()` docstring already explain this correctly.

VERDICT: accept
