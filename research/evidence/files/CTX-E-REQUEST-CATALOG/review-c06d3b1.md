SUBJECT: fafbd18fa2578d2c069302eda5442d786beab5b02b5a9617f5f15d7c857d57a3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking**

1. `engine/request/src/request.cc:161,205` — A1. On `[0,1]`, observation `1.00000000000000001` rounds to `1` and passes. Distinct declared and model epsilons can likewise compare equal. ADR 0005:142–150 requires exact comparisons where rounding changes validation. Compare original decimal values before normalisation and add regression cases.
2. `engine/catalog/src/catalog.cc:167,618` — A2. A predicate `steps ge 9007199254740993` rounds its threshold down to 2^53 and admits a card whose predicate cannot hold within the search range. Preserve exact predicate thresholds when rounding changes applicability and test this boundary.
3. `engine/request/src/request.cc:264` — `CLM-REQUEST-FIELDS` promises every violation. A zero tolerance combined with duplicate QoI IDs reports only the schema violation. Collect independently detectable semantic violations or explicitly scope the claim and header to staged validation.
4. `research/claims/CLM-REQUEST-FIELDS.yaml:20` — The four accepted rows include an ordinary base request and an alternative decimal spelling (`semantic_test.cc:71,132`). Only two exercise numerical boundaries. Change “4 boundary requests” to “4 requests” or supply four genuine boundary cases.
5. `engine/request/include/imce/engine/request/request.h:164` and `engine/catalog/include/imce/engine/catalog/catalog.h:147` — Owning structures are implicitly copyable without documented permission, contrary to CODING_STANDARD §3.9. Document copy semantics for all copyable owning structures or make them move-only.

**Non-blocking**

- `engine/catalog/src/catalog.cc:449` ignores file-status errors. Report unreadable entries instead of silently omitting them.
- `engine/catalog/tests/card_test.cc:166,270` uses shared temporary-directory names and derives the oversized input from the implementation constant. Use unique directories and an independent 1 MiB boundary.
- `engine/catalog/tests/filter_test.cc:6` overstates exactness. `1024/513` is rounded, although the expected decision is correct.

The remaining counts agree, including all 28 filter rows and seven invalid queries. The evidence-class rule, inclusive step cap, invalid-interval suppression, layering and R8/R9 are consistent with the stated scope. No existing tests were weakened. Read-only review only. The evidence round remains pending.

VERDICT: return
