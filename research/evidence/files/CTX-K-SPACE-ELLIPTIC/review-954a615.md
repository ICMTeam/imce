SUBJECT: b582691128c91e36b853da049a3d94052b99b433bebaef0b3d58cc7844dccfab

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Previous history correction | Fixed | The recorded review history remains correct. |
| F1 — Incomplete refusal checks | Open | All four functions and seven counters are covered, but preservation is checked only after the combined calls. |
| F2 — UniformMesh operation sequence | Open | Qualification fixes the reported lookup vulnerability but also changes lookup that existed before migration. |
| Header bit-identity promise | Open | The header still makes the stronger assertion. Non-blocking. |
| Graded-axis NaN handling | Open | The maximum-error calculation still uses `std::fmax`. Non-blocking. |
| Missing GridAxis dependency | Open | The context still omits `CTX-K-MESH-GRID`. Non-blocking pending evidence replacement. |
| F3 — Gradient lookup regression coverage | New | The competing `RecoverFluxOn` overload is never exercised through the gradient recovery path. |

## Blocking findings

### F1 — Refusal checks do not establish preservation after each call

`kernels/space/tests/elliptic_axis_test.cc:315–331,344–362`  
`research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:62–67`

The new helper snapshots all three vectors and seven nonzero work counters, but checks them and the recovery value only after four consecutive calls.

A regression in which refused flux and gradient recoveries each negate the supplied recovery value would restore the original sentinel before the assertion. Both functions would violate the claim independently while the test passed. The invalid-point loop has the same weakness.

**Fix:** Check the snapshot immediately after each refusal, or give each call independent sentinel state and check it before proceeding.

### F2 — Qualification changes previously permitted UniformMesh dispatch

`kernels/space/include/imce/kernels/space/elliptic.h:240–250,472–473`  
`research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:50–53`

The originally reported unqualified assembly and flux-recovery calls are now qualified correctly. However, the pre-migration implementation at `f2c593b^` already used unqualified `Apply(source, ...)` inside `Assemble` at lines 214 and 220, and unqualified `RecoverFlux(...)` inside `RecoverGradient` at line 454.

Consider a valid constant-one source functor whose namespace supplies an exact-match non-template `Apply` returning zero. On a bounded two-cell UniformMesh with unit coefficient and zero boundary values, the original implementation selects that overload and assembles zero load. The new implementation integrates the unit source and produces a nonzero interior solution. All numerical inputs are ordinary finite values.

The unconditional unchanged-operation claim therefore remains false. The newly added probe itself supplies a competing `Apply`, albeit returning NaN.

**Fix:** Keep qualified internal dispatch and explicitly delimit the compatibility claim to calls for which the original implementation selected the intended IMCE operations. Document the intentional correction of prior ADL interference and add a UniformMesh regression covering it. If unrestricted historical dispatch compatibility is required, preserve that dispatch instead.

### F3 — The new regression misses the gradient-specific lookup site

`kernels/space/tests/elliptic_axis_test.cc:56–64,368–392`  
`kernels/space/include/imce/kernels/space/elliptic.h:472–473,698–703`  
`research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:67–70`

`CallsItsOwnStepsWhateverTheCallable` runs `SolveElliptic` and `RecoverFlux` with the probe. It never calls `RecoverGradient` with it.

The public `RecoverFlux` wrapper already calls `RecoverFluxOn` qualified. Reverting only the qualification inside `RecoverGradientOn` would therefore leave this regression passing, even though the competing `adl_probe::RecoverFluxOn` would replace the intended gradient recovery step.

**Fix:** Exercise `RecoverGradient` with the probe source and compare its successful result and all seven work counters against the lambda case. Use the same non-centre point to exercise source quadrature.

## Non-blocking observations

- `kernels/space/include/imce/kernels/space/elliptic.h:47–49` still promises bit-for-bit unchanged results. Align it with the corrected operation-sequence claim. The space test targets do not set `-ffp-contract=off`. The current migration claim makes no cross-implementation bit-identity assertion requiring that flag.
- `kernels/space/tests/elliptic_axis_test.cc:273–278` still permits `std::fmax` to discard an isolated NaN. Check each node value for finiteness.
- `research/contexts/CTX-K-SPACE-ELLIPTIC.yaml:7–10` still needs the GridAxis prerequisite when evidence bindings are updated.

## Remaining review

The node-specific implementation commit stays within its declared output and claim records. The existing B-reference and manufactured-solution numerical tests are unchanged. The previous review record's digest matches its committed report. No additional layer or engine-invariant violation was found.

The deferred CPU and device evidence replacement is excluded from this verdict as requested. No build, configuration or test execution was performed.

VERDICT: return
