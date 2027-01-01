SUBJECT: d5c10012ee4dcbdbb9a8074bfadf0e85472df72cb0f54f18c9b22a9e4b7ddd1b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Previous non-blocking history correction | Fixed | Confirmed from the committed files. `5260a83` recorded review 2 and `775a414` recorded review 3. |
| F1 — Incomplete refusal checks | Open | The new tests do not establish all the claimed refusal and work-preservation behavior. |
| F2 — UniformMesh operation sequence | Open | Unqualified lookup allows a callback's namespace to replace the original assembly operation. |

## Blocking findings

**F1 — Refusal checks are weaker than the claim.**  
`kernels/space/tests/elliptic_axis_test.cc:257–318`, `research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:62–65`

The periodic-axis case exercises only `SolveElliptic` and `RecoverSolution`. The empty and periodic cases check only two of seven work counters, the solution vector, and a shared recovery value.

A regression that charges a source evaluation on empty-axis refusal, or permits periodic-axis flux recovery, would pass these checks. Neither behavior satisfies the claim.

Exercise all four functions on both invalid axes. Check all seven counters, all solve output vectors and the recovery value against their pre-call snapshots after each refusal.

**F2 — The refactoring changes callback-dependent name lookup.**  
`kernels/space/include/imce/kernels/space/elliptic.h:392–393,437–438`, `research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:50–53`

The original solve explicitly called `internal::Assemble`. The new shared body calls `Assemble` unqualified. Likewise, flux recovery previously qualified `internal::Apply`.

A valid coefficient or source functor whose namespace supplies a matching non-template `Assemble` or `Apply` overload can now select that overload through argument-dependent lookup. The previously qualified call could not do so. This can change the numerical operation or return status on ordinary finite inputs, contradicting the unchanged-operation claim.

Qualify these internal calls explicitly, including the new callback-dependent `RecoverFluxOn` call. Add a regression using a callable whose namespace contains a competing overload.

## Non-blocking observations

- `kernels/space/include/imce/kernels/space/elliptic.h:47–49` still promises bit-for-bit unchanged results. The revised claim limits itself to the operation sequence. Align the header with that wording. The space test targets do not set `-ffp-contract=off`, but the revised claim makes no cross-implementation bit-identity assertion requiring that flag.
- The graded-axis order calculation at `elliptic_axis_test.cc:240–245` uses `std::fmax`, which can discard an isolated NaN. An explicit finiteness assertion would strengthen the check.
- The new header depends on `CTX-K-MESH-GRID`, absent from the context's declared inputs. Include that dependency when updating evidence bindings.

## Remaining review

The original B-reference and manufactured-solution numerical tests are byte-unchanged. The new graded-axis checks use independent analytical solutions. Both axis constructors, all 81 agreement points and the claimed refinement ranges are exercised. The node-specific implementation commits stay within its outputs and claim records. No layer or engine-invariant violation was found.

The deferred evidence replacement is excluded from this verdict as requested. No build, configuration or test execution was performed.

VERDICT: return
