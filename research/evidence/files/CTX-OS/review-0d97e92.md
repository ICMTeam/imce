SUBJECT: 777d759a76f58915cc3ccd5dcbac98e58998ceef83040ee657e034eda558c058

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Fixed under the narrowed claim |
| F7. Legacy reviews after reruns | Fixed under the narrowed claim |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews can authorize unreviewed failure retirements | Fixed |
| F18. An invalid named successor is accepted when an ordinary rerun exists | Fixed |
| F19. Incorrect count of affected contexts | Fixed by appended clarification |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands can overlap their retries | Fixed under the narrowed claim |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases |
| F27. A retry can record output from the interrupted attempt | Fixed |
| F28. An unreachable annotated tag object can authorize release history | Fixed |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | Fixed |
| F31. A tag-object ledger entry can still authorize a historical review | Fixed |
| F32. The cross-home test does not establish that each home finds every result | Fixed |
| F33. An unencodable commit object crashes ledger validation and regeneration | Fixed |
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | Fixed |
| F35. Regeneration retains a repeated key when one occurrence is malformed | Fixed |
| F36. Regeneration retains a disproved entry and reports its objects missing | Fixed |
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed for the reported scenario under the documented ownership qualification |
| F38. Context references can bind plan data through claim specifications | **Open, blocking** |
| F39. Tested symbolic links can bind plan data through their targets | Fixed for the reported direct and directory cases |
| F40. Export views can bind plan data through linked parents | **New, blocking** |
| F41. Validation overlooks non-normal plan-data seal keys | **New, blocking regression** |

## Blocking findings

### F38. Context references can still bind plan data through claim specifications

`tools/imce_os/model.py:179–199,818–820,1104–1114`  
`tools/imce_os/ops.py:231–259,659–666,976–978`  
`tests/os/test_plan_data.py:185–208`

The new helper silently skips paths for which `_bad_path` returns true. Context reference validation does not independently require normal-form paths. The subsequent reference reader accepts these paths.

**Failing scenario**

Use the existing fixture with the following reference on CTX-CORE.

```yaml
references:
- ./research/project.yaml
```

Keep the claim's declared and tested input as `core`.

1. `_bad_path("./research/project.yaml")` returns true because normalization removes `./`.
2. `plan_data_paths` skips the path before checking its normalized spelling or resolved target.
3. Context validation finds the existing file. There is no section anchor to check.
4. Evidence recording and sealing use the same helper and therefore miss the reference.
5. `reference_hashes` reads the project file through `state.root / rel`. Its content enters the claim specification.

A subsequent valid gate-date edit changes that specification and makes the claim stale through `ops.py:1033–1037`.

This also works with a redundant separator or a traversable `..` component. The documented normal-form convention does not cure the acceptance failure because `validate` accepts the reference.

The new regression tests use canonical reference spellings exclusively.

**Fix.** Reject malformed reference file components consistently in validation, evidence recording and sealing, before treating a reference as safe. Alternatively, classify their actual resolved targets before accepting them. Add regression cases for `./research/project.yaml`, equivalent paths through redundant components, and a linked reference. Preserve legitimate document and section references.

### F40. Export views can bind plan data through linked parents

`tools/imce_os/model.py:1138–1160,554–568`  
`tools/imce_os/ops.py:95–136,422–441,971–983`  
`docs/OS.md:58–69`

The new exclusions protect directory traversal and the hashing of a final symbolic link. An explicitly exported regular file reached through a linked parent follows a different route.

**Failing scenario**

In the existing two-context fixture, give CTX-CORE its ordinary `core` output and add the following link.

```text
core/api.json
core/plan -> ../research
```

Declare the producer's exports as follows.

```yaml
exports:
- core/api.json
- core/plan/project.yaml
```

Deliver and glue CTX-CORE. Have CTX-TIME record a passing result testing `time` and `core`, with its declared claim input remaining `time`.

The following behavior follows from the committed implementation.

1. `exports_problems` accepts both entries. They are normal-form paths lexically inside `core`.
2. The producer's ordinary directory hash excludes the plan data as intended.
3. The consumer's `tested_hash("core")` selects `_export_view` because CTX-CORE declares exports under that output.
4. `exports` calls `owned_hash` directly on `core/plan/project.yaml`.
5. `_hash_path_now` resolves the linked parent to `research/project.yaml`. The regular-file branch at lines 564–568 hashes its bytes before the directory exclusion logic.
6. The consumer seals with material keys `time` and `core`. Neither key identifies plan data, so the new seal and validation checks accept them.

A valid project-date edit now changes the consumer's tested `core` digest. It also changes the producer's live exports relative to its glued manifest.

No ownership or export declaration changes during that edit. The new ownership qualification therefore does not exclude this case.

This violates A1 and the documented guarantee that a claim cannot bind plan data. The existing link tests do not exercise an export view.

**Fix.** Check export file components against plan data using their lexical and resolved paths, including linked parents. Prevent invalid export entries from contributing to claim hashes through recording, sealing and gluing. Preserve legitimate export narrowing and extension content. Add a producer-and-consumer regression using the scenario above, including the subsequent valid project edit.

### F41. Validation overlooks non-normal plan-data seal keys

`tools/imce_os/model.py:179–189,818–820,1218–1223,1236–1245`  
`tests/os/test_plan_data.py:171–184`

This is a regression introduced by the new `_bad_path` early exit in `plan_data_paths`.

**Failing scenario**

Take the successfully sealed fixture claim used by `test_validate_refuses_a_claim_sealed_over_plan_data`. Insert the following additional key into its `input_hashes`, using the project file's current digest.

```yaml
input_hashes:
  ./research/project.yaml: <64 hexadecimal characters>
```

The existing hash-map validation checks that keys are strings and values are SHA-256 digests. It does not check the keys' normal form.

The new `plan_data_paths` skips the key. Consequently, validation issues neither a malformed-path diagnostic nor the required sealed-over-plan-data diagnostic.

The previous implementation passed the key directly to `is_under`, which normalizes both operands and would have detected this particular path.

Claim staleness can subsequently report a changed set of inputs. That does not satisfy A1's explicit requirement for validation to refuse this research state.

**Fix.** Validate every material seal key's repository path syntax, reserving `claim` for the fingerprint. Reject invalid keys explicitly and retain the resolved plan-data check for valid keys. Extend the existing sealed-key regression with redundant path components and confirm that removing the offending keys restores clean validation.

## Confirmed repairs

**F37.** Both new evidence records omit `docs/decisions`, `research/interfaces` and `research/overlaps` as directory inputs. The exact `docs/decisions/README.md` binding remains. CLM-OS-VALID no longer declares `research/overlaps`.

I checked the remaining directory inputs against CTX-OS's outputs. The shared-path edit reported in review 100 no longer changes any of these bindings. The additional validation test exercises the prohibition on adding a shared path inside an output.

The ownership qualification is explicit in the claim and documentation. I find no remaining instance of the previously reported shared-path failure in the current CTX-OS records.

**F38.** Canonically spelled plan-data references are now refused at the intended boundaries, including references with section anchors. The remaining bypass concerns the inconsistent treatment of non-normal paths.

**F39.** The original direct link, linked-parent and directory-link cases are addressed. The global plan-data exclusions apply to ordinary claim-owned directory hashing, while raw and whole-tree hashing retain their existing behavior. The new directory test checks both target-content independence and sensitivity to changed link text.

F40 concerns a separate path through export processing.

The two previous non-blocking test observations have also been addressed. The expected plan-data locations are independently spelled out, and evidence identifiers use deterministic enumeration.

## Evidence integrity

I independently reconstructed the review subject from the committed context, claim specifications, declared material and owned outputs. It matches the requested digest, the generated brief and both new passing records.

I independently recomputed the following source hashes, tested-input hashes and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-99 | 23 | Match |
| EVD-OS-TESTS-100 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

The recorded source hash for EVD-OS-REVIEW-100 also matches its committed report.

Both new passing records identify `a12ac6bfbd27401aea8b27bb9aefe1a699b2a1bb`. The subsequent commit changes citations, evidence and run bookkeeping only.

The validation record reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,525 evidence records and 33 modules. I independently checked that all 33 baseline modules have a context assignment.

The completed suite reports **350 passing tests in 273.909 seconds**. All 344 previous test identities remain, with six additions. The removed duplicate setup assertion is retained inside `assert_sound`. I found no weakened existing assertion or unexpected skip.

The existing successful manual CI result remains consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | **Return.** Repository validation and baseline module coverage are established. F38, F40 and F41 demonstrate accepted research states that violate the plan-data refusal requirement. |
| A2 | Pass for the recorded suite and its demonstrated refusal cases. The new tests do not cover the blocking cases above. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Lead decision of 2026-12-24 | The original F37 failure is repaired. The valid-edit fixture exercises health, freshness and scheduling for both glued nodes. The broader plan-data exclusion remains incomplete through F38 and F40. |

## Scope and invariants

I reviewed `0c674fea5307..0d97e92f1da9`, including both commit messages and the changes in `a12ac6b` and `0d97e92`.

All fourteen changed paths belong to CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no engine-layer change, new dependency or engine-invariant violation.

The earlier repairs remain intact within the incremental review range.

## Non-blocking observations

- The completed suite retains two temporary-directory cleanup warnings. Neither caused a recorded failure.
- The CTX-OS-specific plan-data test checks declared inputs and outputs. Extending it to inspect the tested paths of cited passing results would provide additional protection against recurrence of F37.

I conducted this review read-only. I did not build the project, run CTest or execute the OS test suite. The blocking scenarios follow from the committed code and fixture behavior.

VERDICT: return
