SUBJECT: e2d2eab4804ba89daf7b4f76fe6edd61ce004f7ef7ed52488e414582214dd0ac

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `foundation/runtime/exec2/` unless otherwise indicated. Header names refer to `include/imce/foundation/runtime/exec2/`.

1. **A1 — Valid empty ranges can be rejected as overflowing.** `range.h:131–151`. `Range<3>(1LL << 40, 1LL << 40, 0)` has three representable extents and exactly zero positions. `Size()` returns `kOverflow` while multiplying the first two extents, before seeing the zero. Both primitives consequently reject the range. Validate all extents first, return zero if any is zero, then multiply. Add regression tests with the zero in each dimension, including execution and reduction identity checks.

2. **A2 — The published floating-point bound is false for supported range sizes.** `execute.h:33–40`, `research/interfaces/execution-2.json:54`, `research/claims/CLM-EXEC2-REPRODUCIBLE.yaml:9–12`. The formula requires `(n−1)u < 1`. For `float`, `n = 16,777,218`, and terms consisting of one `1.0F` followed by zeros, the exact and computed sums are both 1, but the stated bound is negative. At `n = 16,777,217` its denominator vanishes. No arithmetic overflow occurs. State the valid domain consistently, including finite inputs and absence of overflow, and specify a valid bound for larger supported reductions or explicitly delimit the guarantee. Add boundary coverage.

3. **A1 — The empty-range test omits three claimed reducers.** `tests/execute_test.cc:249–273`, `research/claims/CLM-EXEC2-PRIMITIVES.yaml:22–23`. The test exercises Sum, Min and ArgMax. Returning zero for an empty Max, returning position zero for an empty ArgMin, or discarding a user-supplied join identity would escape it. Add Max, ArgMin and a user join with an independently specified nonzero identity in every running context.

4. **A1 — The extrema tests do not establish all the claimed ordering properties.** `tests/execute_test.cc:290–323,352–377`. Only ArgMin is exercised on the rank-2 range. Both planted ordinary ties occur in different chunks, with the smaller position in the earlier chunk. Keeping the left operand on ordinary ties passes those examples even when the tree would encounter a larger position first elsewhere. Likewise, Max ignoring the signs of equal zeros passes because the first zero is positive. Add rank-2 ArgMax, equal extrema at positions such as 1 and 256 that reverse tree visitation order, and a negative zero at position zero followed by positive zeros.

5. **A1 — The exactly-once tests can race when the property fails.** `tests/execute_test.cc:58–63,98–102,125–129,155–161`. Two concurrent visits to an index increment the counter atomically but both write the same ordinary output element without synchronization. That introduces a data race in the very failure case being tested. Return the previous count from `CountVisit` and let only the first visitor write the code, following the existing runtime test.

6. **A1/A2 — OpenMP execution and thread counts are never observed.** `tests/context_test.cc:109–127`, `tests/reproducible_test.cc:198–210`, `tests/exec2_test_support.h:28–47`. A change that routes every accepted OpenMP context through the serial loops while preserving `ResolveHostBackend` passes the numerical checks. The claims specifically name execution with multiple thread counts. In the OpenMP build, observe the actual team size and participating thread IDs inside both primitives, including reproducible and unordered reductions. Control dynamic team sizing for the explicit-count cases.

7. **A1 — The stream completion test cannot detect a missing fence.** `tests/context_test.cc:90–106,178–192`, `tests/exec2_test_support.h:151–157`. Replacing the successful custom-stream fence with an immediate OK still allows the subsequent reduction to observe the writes through stream ordering and the synchronizing `Copy`. The visit tests also perform another fence during readback. Add a CUDA completion observation immediately after the context fence and before any subsequent synchronization, using deliberately outstanding work and an event on the selected stream. Establish that the requested stream actually receives the work.

8. **A1/A3 — The interface probe accepts entries that are not context accessors.** `cmake/check_interface.cmake:89–96,148–150`. Appending `"Host"` to `context_fields` passes because `context.Host()` legally invokes the static factory with default arguments. It exposes no context field. The numeric checks also accept strings such as `"04000"` for `reduce_chunk`, which the generated C++ interprets as octal 2048. Require actual nonstatic accessors with the expected signatures, validate JSON numeric types, and add mutants for these cases.

## Non-blocking findings

- The OpenMP dependency entry remains outstanding under ADR 0016 rule 5 and OS binding rule 8. The proposed claims accurately describe the optional provider and its default. They do not claim that the dependency inventory is complete. Resolve the inventory decision with the lead. The follow-up exists in the working-tree run log but is absent from the reviewed commit.
- The `*Reducer` names are appropriate given the existing `imce::Sum`. Using the fixed device order for both determinisms is consistent with the documented API. The serial unordered path also differs from the reproducible path, as its left-to-right test confirms.
- A3's design is adequate for the stated extension goal. The context carries the ordinal and process group, the primitives receive it explicitly, and unsupported ordinals are refused. Future distributed reductions will need a convention for global located positions.
- The committed diff stays within the declared outputs and node records. No existing test was weakened. The expected reduction pattern, exact integer accumulation and sequential scans are independent of the implementation. I found no layer or engine-invariant violation.

This was a static review of committed HEAD `5ce5029920c5`. All three claims are proposed. No evidence round was assumed complete, and no project build or ctest was run.

VERDICT: return
