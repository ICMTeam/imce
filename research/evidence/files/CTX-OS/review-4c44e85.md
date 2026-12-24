SUBJECT: 0f5617577abf6b31db3f535456211a0f6bae086d5ae8b9c1d6423643bbff8ff6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed under the previous finding's scope |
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
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the existing ownership qualification |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed by refusal at seal |
| F40. Export views can bind plan data through linked parents | Fixed for declared exports by refusal |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed |
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed |
| F46. Validation overlooks prohibited default exports | Fixed |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | Fixed |
| F50. The revised positive control no longer exercises sealing | Fixed |
| F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim | Fixed |
| F52. Legacy-source exception accepts newly malformed records | Fixed |
| F53. Deletable raw output can enter material input hashes | Fixed for both reported scenarios |
| F54. Queue output can escape its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents can authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken existing exclusion regressions | Fixed |
| F58. Raw-output independence tests do not establish the full claimed behavior | Fixed |
| F59. Validation accepts the gate-output directory as a source | Fixed |
| F60. Overlap checks can depend directly on deletable raw output | **Open, partially fixed** |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The new overlap regression uses an unsupported operand for `file_exists` | **Open, new** |

## Blocking findings

### F60. An overlap operand can still depend on a route through raw output

`tools/imce_os/model.py:218–224,372–378,1546–1553`  
`tools/imce_os/ops.py:824–831,841–843,1332–1339,1597–1614`  
`research/claims/CLM-OS-REFUSALS.yaml:100–106`

The new validation rejects operands spelled inside `.imce-evidence` and linked operands whose final resolved destination lies there. It misses a link whose route enters that directory and then leaves it.

**Failing scenario**

Use the existing two-context fixture with its ordinary `core/api.json` and `time/api.json` interface files. Create this additional link inside `core`.

```text
core/result -> ../.imce-evidence/../core/api.json
```

Add a required overlap check.

```yaml
- id: extra
  type: value_equal
  left: {file: time/api.json, pointer: /precision}
  right: {file: core/result, pointer: /precision}
```

Deliver and glue CTX-CORE, then deliver CTX-TIME with matching precision.

1. With `.imce-evidence/` present, the linked operand resolves to `core/api.json`. Validation accepts it, and the overlap passes.
2. Delete `.imce-evidence/`, as expressly permitted by `docs/OS.md`.
3. Non-strict `Path.resolve()` still normalizes the route to `core/api.json`, so validation continues to accept the overlap.
4. The operating system can no longer traverse the link. `_operand` finds no file, and the overlap becomes pending.
5. CTX-TIME cannot glue because CTX-CORE is already glued. The required overlap also changes the cover report.

The repaired `_link_digest` correctly keeps the link's material hash unchanged throughout this scenario. The overlap evaluator independently follows the link and changes its answer.

This falls within the revised claim. The operand is an ordinary repository path, `right.file` is explicitly listed, and the link uses the exact intermediate-directory route now covered by the F53 regression. Deleting raw output changes glue and gate answers despite the stated independence guarantee.

**Fix**

Extend the overlap operand refusal to detect entry into the raw directory anywhere along a linked route, including linked parents. Reuse the route-walking logic already employed for hashing, or refuse linked overlap operands if the specification is narrowed accordingly.

Apply the same refusal before overlap evaluation so consumers that call `check_overlap` without structural validation cannot read prohibited operands.

Add a regression using the linked `right.file` above. Require refusal both before and after removing the raw directory, with an ordinary interface operand as a positive control.

### F63. The new `file_exists` fixture does not test a supported existence operand

`tests/os/test_raw_output.py:362–386`  
`tools/imce_os/model.py:1521–1535,1546–1553`  
`tools/imce_os/ops.py:841–843,861–867,902–903`  
`research/claims/CLM-OS-REFUSALS.yaml:99–101`

The new fixture constructs this check.

```yaml
- id: extra
  type: file_exists
  path: .imce-evidence/CTX-CORE/previous.log
```

The evaluator implements `file_exists` using `check["file"]`. Its `path` operand belongs to `digest_of`.

The fixture receives the expected diagnostic because `_operand_paths` recursively collects every string under a key named `path` or `file`, without considering the check type. The check itself cannot evaluate successfully even with an ordinary existing file. It fails with a missing `file` key.

**Failing scenario**

Remove raw-output validation specifically for the actual `file_exists.file` operand while retaining validation of `value_is.file`, `value_equal` operands and generic `path` keys.

Every new overlap assertion can still pass. The existence check that originally motivated F60 can again consume a raw result.

Likewise, the new `path` fixture never exercises a valid `digest_of` check. The ordinary positive control restores the original `value_equal` check, so it cannot establish that either of these two check types was correctly constructed.

This is a test that does not exercise the behavior it claims to cover.

**Fix**

Use separate, valid fixtures for both supported operand forms.

```yaml
- id: raw-exists
  type: file_exists
  file: .imce-evidence/CTX-CORE/previous.log
```

```yaml
- id: raw-digest
  type: digest_of
  file: core/api.json
  pointer: /sha256
  path: .imce-evidence/CTX-CORE/previous.log
```

Provide ordinary-file controls for each, with an independently calculated expected digest for the second. Establish that each control evaluates successfully and that substituting the raw operand produces the specific validation refusal.

Retain the existing `value_is`, `left.file` and linked `right.file` cases.

## Confirmed repairs

### F53. Material hashing and non-exported outputs

`tools/imce_os/model.py:588–601,1250–1255`  
`tests/os/test_raw_output.py:354–360,435–451`

The new `_route_enters` check covers the intermediate-directory link from the previous report. It returns the link text before the operating system's traversal failure can contribute an `ENOENT` marker.

The regression delivers and glues CTX-CORE, removes the raw directory, reloads state, and compares the run digest, tested-input hash and review subject. It also checks context health and claim freshness.

The output validation now examines the context's entire output list independently of its effective exports. The negative fixture explicitly exports only `core`, leaving the prohibited output outside the export list.

Both previously reported F53 scenarios are addressed.

### F58. Successful glue after deletion

`tests/os/test_raw_output.py:271–300`

The revised helper confirms that CTX-TIME's own raw result exists after delivery. In the deletion branch it removes the entire directory and asserts its absence immediately before glue. In the mutation branch it overwrites the result and checks the replacement content.

Both branches require successful glue and subsequent health. The previously lost assertion is restored.

### F59. Strict gate-directory descendant

`tools/imce_os/model.py:1440–1444,1453–1459`  
`tests/os/test_raw_output.py:213–222`

Validation now excludes equality with `.imce-evidence/gates`. Combined with the general source-path normal-form check, this agrees with the recorder's strict-descendant requirement for current gate results.

The fixture first validates an actual recorded gate result, then substitutes the directory itself and requires a gate-specific diagnostic.

### F61. Declared and default exports

`tests/os/test_raw_output.py:335–352`

The two fixtures now exercise explicit and default exports separately. Both require the export-specific diagnostic, which distinguishes the export check from the separate output-path refusal. Restoring an ordinary export removes the raw-output diagnostic.

### F62. Link text contributes to hashes

`tests/os/test_raw_output.py:409–433`

The regression retargets a single link among four paths. The first two targets have identical bytes, and the remaining two are missing.

It compares every pair independently for the run digest, tested-input hash, directory hash and raw directory hash. A constant digest for links into raw output would fail these assertions.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing baseline-module and plan-data refusal coverage remains intact. Current committed validation evidence is pending. |
| A2 | Return. F60 and F63 leave a material dependency and a regression coverage defect. |
| A3 | The unchanged workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |
| Third lead decision, raw output | F53, F58, F59, F61 and F62 are repaired. Overlap independence remains incomplete. |
| Numeric domain and fetch timeout | Unchanged in this range. Previous assessment stands. |

The three newly committed evidence records name the preceding implementation at `532aa60b89ba4bbd279addb70c6c5e9c595de84f` and its previous review subject.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-110 | Pass |
| EVD-OS-TESTS-111 | 385 tests passed |
| EVD-OS-REVIEW-112 | Return |

The committed review report's SHA-256 matches its evidence record. The three appended run-log entries agree with the corresponding records.

The CI workflow's current SHA-256 matches the tested input recorded in EVD-OS-CI-11. Git lists no tracked paths under `.imce-evidence`.

All three claims remain proposed. The uncommitted EVD-OS-VALIDATE-113 and associated run-log change were excluded from this committed-diff assessment. The absence of committed results for the current repair is consistent with the active lifecycle.

## Scope and invariants

The requested range contains one commit, `4c44e8562625`, with nine changed paths. Its implementation, tests and documentation are within CTX-OS outputs. The remaining changes are its own claim, evidence and run records.

I found no engine-layer changes, engine-invariant violations, new third-party dependencies, changes to another node's evidence or weakening of an existing assertion in this incremental range.

## Non-blocking observations

- `_operand_paths` also examines `file` and `path` keys inside literal comparison values. A `value_is` check comparing an interface object containing such a string could receive a spurious raw-output diagnostic. Restricting extraction to operands defined by each check type would avoid this.
- The F62 regression comment attributes the finding to EVD-OS-REVIEW-109. It originated in EVD-OS-REVIEW-112.
- `git diff --check` reports trailing spaces in the preserved review report. These are Markdown line breaks in the pinned historical document.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, and confirmed the subject and HEAD. I independently reviewed the committed incremental diff, commit message, relevant implementation, fixtures and records. Previously closed findings retain their prior dispositions where the incremental change does not affect them. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
