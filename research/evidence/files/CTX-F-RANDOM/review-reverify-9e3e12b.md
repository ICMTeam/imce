SUBJECT: 082a4be01d7ad84171fb3218c2f514c0691e613901db1f52e99f90713415c1c6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Mixed C++/CUDA linkage | Fixed | Separate inline namespaces and mixed-translation-unit parity and refusal tests remain intact. |
| 2. Normal intermediate overflow | Fixed | Standard-normal evaluation, fused multiply-add and extreme-scale regression remain intact. |
| 3. Gamma intermediate overflow | Fixed | Mantissa and exponent scaling and the guarded exponent division remain intact. |
| 4. Chi-square threshold | Fixed | Numerical inversion and independent quantile checks remain intact. |
| 5. Box–Muller reference | Fixed | Signed samples and independent long-double references remain intact. |
| 6. Invalid KS samples | Fixed | Nonfinite sample and CDF rejection remains covered. |
| 7. Sphere marginals | Fixed | Circle and three-dimensional sphere marginal checks remain intact. |
| 8. Halton accuracy and bases | Fixed | Independent sieve and integer-fraction comparisons remain intact. |
| 9. Hammersley refusal buffer | Fixed | Wrong-size buffer sentinel check remains intact. |
| 10. Fill coverage | Fixed | Enumerated lengths and unchanged-storage refusal checks remain intact. |
| 11. Scripted normal zero-output checks | Fixed | Both standard-normal assertions and the four-call check remain intact for both precisions. |
| 12. Sphere statistical claim | Fixed | The claim correctly distinguishes KS checks in dimensions 2 and 3 from moment checks in dimensions 1 and 10. |

## New blocking findings

None.

## Incremental verification

- **Reviewed content.** The generated brief reproduces the requested subject. The committed range `49f4713918b5..8632cdd39e13` leaves `foundation/random`, `research/interfaces/random.json`, `notices/CTX-F-RANDOM.txt`, the node's acceptance items and both claim specifications unchanged. The claim-file changes record verification, evidence and seals from the previous round.
- **A1 and A2.** The engine, distribution, sequence and device-fill checks retain their previously reviewed coverage and independent references. No random test was weakened. The changed inputs introduce no new numerical assumptions or execution requirements for either acceptance item.
- **Scope exports.** `research/contexts/CTX-SCOPE-2.yaml:18-20` retains the port map and ADR 0016 as exports. Neither random claim nor its implementation or tests consumes the removed manifest or capability-check paths. The port map's Joe–Kuo provenance requirements remain unchanged. `docs/capabilities.yaml:253-261` still assigns `foundation.random` and its tests to CTX-F-RANDOM.
- **Providers and layers.** ADR 0016's cuSPARSE ownership change and the additional dependency entries introduce no provider dependency into `foundation.random`. The foundation implementation changes in the reviewed range are confined to `foundation/linalg/factor` and `foundation/sparse/cusparse`. The scalar implementation and random execution interfaces remain unchanged. I found no new layer, dependency or engine-invariant violation.
- **Records.** The preserved review-3 report matches its recorded SHA-256. The historical device log at `b8e3f94` also matches its recorded digest and identifies the RTX 3060, CUDA 13.3 and passing mixed-translation-unit tests in both configurations. Its subsequent removal is covered by the raw-output migration rule in `docs/OS.md`.

## Non-blocking observations

- The lead decision is recorded at `research/runs/CTX-SCOPE-2.jsonl:34`. Subsequent verification and glue events now follow it.
- The generated brief correctly identifies CTX-F-SCALARS as active, the previous evidence as stale against changed input exports, and the outstanding integration result covering `foundation`. This acceptance concerns the reviewed change. Fresh results and prerequisite closure remain necessary before gluing.

I reviewed the committed diff, commit messages, generated brief, implementation, tests and relevant evidence records. I performed no build or test run.

VERDICT: accept
