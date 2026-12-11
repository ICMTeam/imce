SUBJECT: fb195539491785755b3dd156fe504d89455c3c899454130eb43fe76a46dcb4c2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The eight specific examples in review 51 are fixed. Two ordinary workflows still defeat the checks behind items 3 and 4: a seal can adopt changed content the pass omitted, and deleting an ignored file can clear a failure without a rerun.

`CLM-OS-VALID` and `CLM-OS-CI` hold. Validation exited 0, all 27 baseline modules have a context owner, and both recorded CI jobs passed the four required checks. `CLM-OS-REFUSALS` holds as worded: the recorded suite passed all 216 tests and includes the listed refusal cases. The two findings below meet the separate blocking bar for a listed refusal that fails in an ordinary workflow. I verified the source hashes, tested hashes, claim specifications, and prerequisite manifests of all three cited records.

### BLOCKING

1. **Deleting an ignored file retroactively clears its failure.** I used recorder-generated evidence for a failure testing an ignored `.pyc` and a later pass of the same command and configuration testing `tools/imce_os`. The failure correctly remained unresolved while the file existed. Simulating its deletion changed `unresolved_failures` from `['EVD-PROBE-F']` to `[]` without another run. `covers` treats present-day absence as proof that the earlier directory pass tested the path. Require a recorded hash or explicit `ABSENT` for a failed path omitted from the directory hash. Extend the regression through deletion and require the failure to remain open until a pass explicitly tests the absent path. [model.py:177](<repo>/tools/imce_os/model.py:177) · [ops.py:752](<repo>/tools/imce_os/ops.py:752)

2. **A seal can adopt a changed link target inside a declared directory.** I modeled `foundation/src/layer.cc` as a tracked link to `foundation/prototypes/adr0012/src/exec.cc`, declared `foundation/src` as the claim input, and recorded a pass testing `foundation`. The parent hash excluded the other node’s prototype and retained only the link text. The `foundation/src` hash included the target bytes. Changing those bytes left the recorded parent hash equal, changed the declared input hash, and `seal_claim` adopted the new hash. The claim input itself was a regular directory. Bind the declared directory’s digest at run time, or require it as an explicit tested path when the parent applies different link-target exclusions. Add a seal regression that changes the target after the pass. [ops.py:83](<repo>/tools/imce_os/ops.py:83) · [model.py:294](<repo>/tools/imce_os/model.py:294) · [ops.py:590](<repo>/tools/imce_os/ops.py:590)

### NON-BLOCKING

- A hand-authored malformed claim can still preserve its begin digest across a type correction. I changed the YAML input `[2026-12-11]` to `['2026-12-11']`. `canonical_hash` stringified the date, and `evidence add --dry-run` accepted the earlier digest. Rejecting non-string inputs at `run begin` would cover this case. [ops.py:170](<repo>/tools/imce_os/ops.py:170) · [model.py:82](<repo>/tools/imce_os/model.py:82)
- The runner and persisted-record validator still disagree on a form feed *within prose*. With `Detail.\fVERDICT: return` followed by a physical `VERDICT: accept` line, the runner accepts the report and `_report_verdict` rejects it. Use the same physical-line rule in both readers. [model.py:661](<repo>/tools/imce_os/model.py:661) · [model.py:673](<repo>/tools/imce_os/model.py:673)
- Outside a Git checkout, `covers` rejects a regular file named `__pycache__` even though `hash_path` includes it. Apply the cache-directory filter to ancestor components for regular files. [model.py:182](<repo>/tools/imce_os/model.py:182) · [model.py:412](<repo>/tools/imce_os/model.py:412)

The committed delta stays within CTX-OS outputs and records. No existing test was weakened, and no engine layer changed. I used the recorded full-suite run, reran validation, and kept the counterexample probes in memory. I modified no files.

VERDICT: return
