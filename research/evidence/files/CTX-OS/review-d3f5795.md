SUBJECT: 211b4fb210b8c291c4ffd6fcc0c2004369f2f744bb907f5b3f159af6f6eb00de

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
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the documented ownership qualification |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed for the previously reported cases |
| F40. Export views can bind plan data through linked parents | Fixed for the reported regular-file case |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed for verified claims. F47 addresses the expanded requirement. |
| F42. The export regression does not establish route binding | Fixed |
| F43. Intermediate links can conceal a plan-data reference | Fixed |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | **New, blocking** |
| F46. Validation overlooks prohibited default exports | **New, blocking** |
| F47. Seal-key validation falls short of the lead's refusal rule | **New, blocking** |
| F48. The required export normal-form refusal lacks regression coverage | **New, blocking** |

## Blocking findings

The last lead decision in `research/runs/CTX-OS.jsonl:105` explicitly requires validation to refuse any claim input, context reference, export or seal key that resolves onto plan data, passes through a symbolic link, or is outside normal form. It requires a test for each refusal and explicitly classifies an accepted case within that rule as blocking.

The revised reference implementation meets that requirement. The export and seal-key implementations do not.

### F45. Validation accepts exports through symbolic links

`tools/imce_os/model.py:1136,1151–1155,1187–1209`  
`tests/os/test_plan_data.py:224–259`

`exports_problems` checks the export's syntax and lexical containment within an output. The additional validation checks whether the route visits plan data. Neither rejects an otherwise valid path containing a symbolic link.

**Failing scenario**

Use the existing CTX-CORE fixture with these files.

```text
core/api.json
core/alias.json -> api.json
core/current -> stable
core/stable/api.json
```

Declare either export independently.

```yaml
exports: [core/alias.json]
```

```yaml
exports: [core/current/api.json]
```

Both spellings are normal repository paths inside the declared `core` output. Neither route visits plan data. Both therefore pass the export checks, despite the final link in the first case and linked parent in the second.

The new export regression uses a linked parent leading specifically into plan data. Its validation assertion would still pass if validation accepted every other link, as the implementation currently does.

**Fix.** Apply the existing `_linked` check to the file component of each export. Keep the plan-data diagnostic separately so the existing regression remains meaningful. Add refusal cases for a direct link and a linked parent targeting ordinary files, with an ordinary unlinked export as a positive control.

### F46. Validation overlooks prohibited default exports

`tools/imce_os/model.py:1126–1136,1151–1155,1191–1192`  
`tools/imce_os/ops.py:422–431`

The effective export list defaults to every output when `exports` is absent. Validation checks plan-data membership only for explicitly declared exports.

**Failing scenario**

In the clean two-context fixture, give CTX-CORE the following output declaration and leave `exports` absent.

```yaml
outputs:
  paths: [core, research/project.yaml]
```

The fixture's shared paths are `NOTICE` and `.github/workflows`. The added output overlaps neither of them nor CTX-TIME's output.

1. The output passes `_bad_path`.
2. The shared-path check passes.
3. `exports_problems` immediately returns an empty list.
4. The explicit export loop examines no entries.
5. `ops.exports` nevertheless includes `research/project.yaml` in the effective exports.

Moreover, `_not_owned_now` excludes plan-data paths other than the named path itself. The ordinary file hash therefore binds the project document when it is this default export.

This is an effectively exported plan-data file that validation accepts. The example concerns the required structural refusal, independently of the qualification about subsequent ownership changes.

The same omission permits a symbolic-link output to become a default export.

**Fix.** Derive the effective export paths for validation using the same default as `ops.exports`. Apply the plan-data and link checks to those paths as well as explicitly declared exports. Add regressions with omitted `exports` for both a plan-data output and an ordinary linked output.

### F47. Seal-key validation falls short of the lead's refusal rule

`tools/imce_os/model.py:1267–1272,1285–1298`  
`tools/imce_os/ops.py:901–911,970–983,1009–1016`  
`tests/os/test_plan_data.py:173–201`

There are two gaps in the material seal-key checks.

**Failing scenario A — a verified seal contains an ordinary linked path**

Create an ordinary file and link in the fixture.

```text
core/api.json
core/alias.json -> api.json
```

Deliver CTX-CORE with its ordinary declared input `core` and passing evidence testing both `core` and `core/alias.json`.

`claim_inputs` includes the additional tested path. The path is normal and never visits plan data, so sealing can record it. Validation checks its spelling and plan-data membership but never calls `_linked` on the key.

The verified claim consequently passes this structural check with a linked material seal key.

**Failing scenario B — a proposed claim retains a prohibited seal key**

Take a delivered claim, change its status to `proposed`, and retain its `input_hashes`. Add a validly formatted SHA-256 entry under either of these keys.

```yaml
research/project.yaml: <64 hexadecimal characters>
./core: <64 hexadecimal characters>
```

The mapping's type check passes. The path checks are entirely inside the `status == "verified"` branch, so neither key is refused.

Review 102 listed this lifecycle restriction as non-blocking under the earlier qualification. The new lead decision explicitly requires refusal of **any seal key** meeting the prohibited conditions and gives no lifecycle exception.

**Fix.** Check material `input_hashes` keys whenever the mapping is present, excluding the reserved fingerprint key `claim`. Apply normal-form, link and plan-data checks independently of lifecycle status. Keep the requirement that a verified claim must have a seal inside the verified branch.

Add regressions for ordinary direct and parent links in verified seals, and forbidden material keys retained in proposed or refuted claims. Ensure sealing cannot produce a record that the resulting structural validator would reject.

### F48. The required export normal-form refusal lacks regression coverage

`tools/imce_os/model.py:1200–1206`  
`tests/os/test_repair.py:259–265`  
`tests/os/test_plan_data.py:224–259`  
`research/runs/CTX-OS.jsonl:105`

The implementation checks export path normal form, but I found no regression establishing that refusal.

The existing export validation test covers an export outside the node, an invalid section slug and a duplicate entry. The plan-data regression uses a normal spelling through a linked parent.

**Failing scenario**

Consider an implementation that removes `_bad_path(rel)` from the export syntax check while retaining section-slug validation, containment, duplicates and plan-data classification.

An ordinary export such as the following would pass lexical containment because `is_under` normalizes its operands.

```yaml
exports: [core/./api.json]
```

The existing export assertions would still pass. The separate output-path, claim-input, reference and seal-key tests do not exercise this export branch.

The lead decision requires a test for each refusal. This one is missing.

**Fix.** Add a focused validation regression for non-normal export file components inside an ordinary output, including `core/./api.json`, `core//api.json` and a traversable parent spelling. Assert the export-specific normal-form diagnostic and retain a normal-path positive control.

## Confirmed repairs

**F38.** `model.reference_problems` now rejects non-list references and lists containing non-string entries before interpreting their file components. Context validation, evidence recording and sealing all call it. The mapping regression checks the diagnostic at all three boundaries and verifies that no record or seal was written.

**F42.** The amended export test retargets the same linked parent to a distinct excluded file containing identical bytes. It checks the producer's affected export digest, the unchanged independent API export and the consumer's tested digest. The earlier constant-digest counterexample would now fail.

**F43.** The shared reference check rejects a linked route independently of its final destination. `_route_visits_plan_data` also recognizes the intermediate project-file location in the reported example. The new regression exercises both reference refusal and refusal at seal for the corresponding tested path.

**F44.** Absolute references now receive the normal-form diagnostic at validation, recording and sealing. The test additionally establishes plan-data classification for the absolute project-file route and checks that refused operations leave no record or seal hashes.

The earlier repairs remain intact within the incremental range, subject to the qualifications carried forward in the ledger.

## Evidence integrity

I independently reconstructed both review subjects from committed files, using the context content, claim specifications, material inputs and owned outputs. The current subject matches the requested digest, generated brief and both new passing records. The previous subject matches EVD-OS-REVIEW-102.

I also independently recomputed the following source, tested-input and claim-specification hashes.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-101 | 23 | Match |
| EVD-OS-TESTS-102 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |
| EVD-OS-REVIEW-102 | 17 | Match against the previous reviewed commit |

Both new passing records identify `74be675b87b3c45ad0b259cac27c654392505c8b`. The subsequent commit changes evidence citations, result files, records and run bookkeeping.

The recorded validation reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,531 evidence records and 33 modules. I independently checked that all 33 baseline modules have a context assignment.

The completed suite reports **354 passing tests in 272.130 seconds**. All 353 previous test identities remain, with one addition. The changed diagnostic expectations correspond to the revised error messages. I found no weakened existing behavioral assertion or unexpected skip.

The retained manual CI evidence is consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | **Return.** Repository validation and baseline module coverage are established. F46 demonstrates an accepted default export of plan data. F45 and F47 violate the additional structural refusal requirements. |
| A2 | **Return under the lead decision.** The recorded suite passed and retains the original refusal cases. F45–F48 identify missing required refusals and regression coverage. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Lead decision of 2026-12-24, part (a) | The cited passing records and declared CTX-OS inputs avoid plan data. The ordinary valid-edit regressions exercise freshness, health and scheduling for both glued nodes under the stated ownership qualification. |
| Lead decision of 2026-12-24, part (b) | **Return.** The reference repair is sound for the reported cases. Export and material seal-key validation remain incomplete, and export normal-form refusal lacks the required test. |

## Scope and invariants

I reviewed `1d0608894dea..d3f57950bc3d`, including both commit messages and the changes in `74be675` and `d3f5795`.

All thirteen changed paths belong to CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no engine-layer change, new dependency or engine-invariant violation.

## Non-blocking observations

- The completed suite retains two temporary-directory cleanup warnings. Neither caused a recorded failure.
- The CTX-OS-specific plan-data regression still examines declared inputs and outputs only. Extending it to inspect the tested paths of cited passing results would protect against recurrence of F37.
- The new reference test establishes the linked-path diagnostic using a route that also visits plan data. An additional ordinary linked-document case would make the independence of the link refusal especially clear.

I conducted this review read-only. I did not build the project, run CTest or execute the OS test suite. The blocking scenarios follow from the committed implementation and fixture definitions.

VERDICT: return
