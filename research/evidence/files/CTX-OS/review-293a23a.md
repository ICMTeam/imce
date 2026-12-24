SUBJECT: a6ff95f1e728d6fb58319a713efbcbae996c3421d250e26a10d706850ca9aace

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
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the ownership qualification carried forward from review 103 |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed by refusal at seal under the revised contract |
| F40. Export views can bind plan data through linked parents | Fixed for declared exports by refusal |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed |
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes support for indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed for declared exports. F46 covers the remaining default-export case. |
| F46. Validation overlooks prohibited default exports | **Open, blocking.** The original examples are fixed, but default exports containing a literal `#` escape the rule. |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | **New, blocking** |

## Blocking findings

### F46. Default exports containing a literal `#` escape link and plan-data validation

`tools/imce_os/model.py:214–223,851–853,1114–1123,1139`  
`tools/imce_os/ops.py:33–34,419–435`  
`tests/os/test_plan_data.py:219–235`

The new `export_problems` correctly obtains the default exports from `outputs.paths`. It then applies `entry.partition("#")[0]` to every entry, including default exports.

That interpretation differs from `ops.exports`. For an omitted `exports` field, `ops.exports` hashes each complete output path. Section syntax applies only to explicitly declared exports.

A literal `#` is valid in a repository filename in the recorded Linux environment. `_bad_path` permits it.

**Failing scenario**

Use the existing two-context fixture with these files.

```text
core/api.json
core/alias#current -> ../research/project.yaml
```

Give CTX-CORE the following declaration and omit `exports`.

```yaml
outputs:
  paths:
    - core
    - "core/alias#current"
```

The output is in normal form. It overlaps neither a shared path nor another context's output.

1. The ordinary output-path checks accept `core/alias#current`.
2. `exports_problems` returns no problems because `exports` is absent.
3. `export_problems` passes `core/alias` to `path_problems`.
4. The truncated path is neither linked nor plan data.
5. `ops.exports` nevertheless exports the complete `core/alias#current` path.

The same omission permits an ordinary symbolic link targeting `api.json`, or a linked parent such as `core/current#stable/api.json`.

This is an effective export that passes through a symbolic link. It falls directly within A1 and part (b) of the second lead decision. The counterexample uses a normal repository-relative output spelling.

**Fix.** Apply section splitting exclusively to declared exports. Pass each default output to `path_problems` unchanged. Add regression cases for a literal `#` in a default-export filename and linked parent, including an ordinary target and a plan-data target. Use an unlinked file containing `#` as a positive control.

The original F46 examples involving `research/project.yaml` and `core/alias.json` are correctly refused by this revision.

### F49. The rewritten tests weaken the claimed recording and sealing refusal coverage

`research/claims/CLM-OS-REFUSALS.yaml:74–82`  
`tests/os/test_plan_data.py:165–217,253–264`  
`tests/os/test_plan_data.py` at `d3f57950bc3d:140–155,261–303`

The revised claim expressly says the tests show that `evidence add` and `claim seal` refuse claims whose references or declared inputs violate the rule, leaving no record or seal.

The rewrite removes several assertions that previously established this behavior.

| Case | Previous coverage | Current coverage |
|---|---|---|
| Mapping-valued references | Validation, recording and sealing, with diagnostic and write checks | Validation only |
| Absolute reference | Validation, recording and sealing | Validation and recording |
| Linked reference | Validation, recording and sealing | Validation and recording |
| Declared plan-data input at recording | Specific plan-data refusal diagnostic | Any `StateError` |
| Reference refusal at sealing | Multiple prohibited forms | One ordinary plan-data path |

In particular, the mapping case at lines 204–206 is immediately replaced with a valid document reference. Neither recording nor sealing is attempted with the mapping. The subsequent sealing assertion exercises only `research/project.yaml`.

The tested-path sealing loop at lines 253–264 exercises a different boundary. It cannot establish that the context-reference check at sealing remains effective.

**Failing scenario**

Consider a regression in `seal_claim` that retains the direct plan-data reference check, but ignores mapping-valued references and ordinary linked references. Keep `validate`, `add_evidence` and material tested-path checks unchanged.

The rewritten reference test still passes its sealing assertion. The tested-path loop also passes. The previous mapping and linked-reference sealing assertions would have detected the regression, including a refusal for an unrelated reason.

Likewise, replacing the specific declared-input recording assertion with `assertRaises(StateError)` allows a different error to satisfy the test without establishing the claimed refusal.

The current implementation does call the relevant checks. The defect is in the evidence supporting the expanded test claim and the loss of previously established behavioral assertions. The second lead decision retains these refusal requirements and the revised claim explicitly describes them.

**Fix.** Restore the boundary-specific assertions for the mapping, absolute and linked reference cases. Exercise sealing against an otherwise deliverable claim, assert the relevant refusal diagnostic and verify that no seal was written. Preserve the recording checks for mappings and restore diagnostic assertions for declared-input recording. The new parameterized cases can accommodate these checks without restoring the superseded indirect-hashing behavior.

## Confirmed repairs

**F45.** Declared exports now receive `path_problems` independently of lexical containment. The ordinary direct-link and linked-parent cases have explicit diagnostic assertions and an unlinked positive control.

**F47.** `seal_key_problems` checks material keys independently of claim status. The new tests exercise verified, proposed and refuted claims, including ordinary links, linked parents, plan data and malformed spellings. `seal_claim` applies the rule to material inputs before writing hashes. The reserved fingerprint key remains excluded as intended.

**F48.** The declared-export regression now requires an export-specific normal-form diagnostic for redundant path components, duplicate separators, parent traversal and absolute paths. Removing the normal-form check from the shared rule would fail these assertions.

**F38–F44.** The remaining reference and seal refusal implementations preserve the relevant protections under the revised contract. The removed route-specific hashing behavior is outside the second lead decision's support requirement. F49 concerns the loss of refusal assertions that remain within the current claim.

## Evidence integrity

I independently reconstructed the current and previous review subjects from committed files, using the content contexts, claim specifications, declared material inputs and output hashes. Both match their respective records. The current subject also matches the requested digest and generated brief.

I independently recomputed the source-file hashes, tested-input hashes and claim-specification hashes for the following records.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-102 | 23 | Match |
| EVD-OS-TESTS-103 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |
| EVD-OS-REVIEW-103 | 17 | Match against the previous reviewed commit |

Both new passing records identify `f30ec41379c8b3c4b9743253fe0ddd9db2f5beed`. The subsequent commit changes evidence citations, result files, evidence records and run bookkeeping.

The validation result reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,534 evidence records and 33 modules. I independently checked that all 33 baseline modules have a context assignment.

The completed suite reports **347 passing tests in 433.146 seconds**. Comparing recorded test identities against the previous 354-test run gives thirteen removed identities and six new identities, all confined to `test_plan_data`. I found no unexpected recorded skip. The reduction reflects the rewritten tests and narrowed scope, with the remaining coverage defect described in F49.

The retained manual CI evidence is consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | **Return.** Repository validation and baseline module coverage are established. F46 demonstrates an effective default export that validation accepts contrary to the revised acceptance text. |
| A2 | **Return on the associated claim.** The recorded suite passed, and the original invalid-state, self-review, incompatible-overlap, stale-claim and oversized-brief cases remain. F49 identifies weaker coverage than CLM-OS-REFUSALS claims. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Second lead decision, part (a) | The cited passing records and declared CTX-OS inputs avoid the three plan-data paths. The fixture establishes freshness, health and scheduling for the stated ordinary edits under the ownership qualification. |
| Second lead decision, part (b) | **Return.** F46 is an accepted prohibited export. F49 identifies lost coverage of refusal behavior retained in the revised claim. |

## Scope and invariants

I reviewed `d3f57950bc3d..293a23adb537`, including the commit messages and changes in `f30ec41` and `293a23a`.

All fourteen changed paths belong to CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no engine-layer change, new dependency or engine-invariant violation.

## Non-blocking observations

- The default-export branch of the new regression uses only two cases, despite the broader matrix described in the implementation notes. Existing output-path tests independently exercise normal-form refusal. Extending the default-export loop to the full applicable matrix would make the coverage clearer.
- The CTX-OS-specific repository regression examines declared claim inputs and outputs. A direct check of cited passing records' tested paths would protect the evidence aspect of part (a) against future regressions.
- The rewrite removes the unknown-overlap-check regression along with the overlap plan-data tests. Removing overlaps from the plan-data classification is consistent with the second decision. Retaining the independent structural check for an unknown overlap type would preserve useful coverage.
- The recorded suite retains two temporary-directory cleanup warnings. Neither caused a recorded failure.

I conducted this review read-only. I did not build the project, run CTest or execute the OS test suite. The blocking scenarios follow from the committed implementation and fixture definitions.

VERDICT: return
