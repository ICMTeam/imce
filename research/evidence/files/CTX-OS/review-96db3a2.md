SUBJECT: 54ceb2abe23c243b358f9dc067e02dbd593197e301d032078016e53c212a30af

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Review 52 lists five findings: two blocking and three non-blocking. The exact ignored-file example is fixed, but a directory pass can still clear an omitted path’s failure. The implementation refuses the reported link case, but its regression does not reproduce the hash discrepancy. All three previous non-blocking examples are fixed.

### BLOCKING

1. **Deleting an ignored directory can still clear its failure without a rerun.** The repository ignores `.vscode/`. Once `tests/os/.vscode` is absent, `git check-ignore --no-index` exits 1 for that name and 0 for the same name with a trailing slash. `covers` therefore credits a pass on `tests/os` with testing the directory. Using recorder-generated dry-run records, I confirmed that the parent pass cleared an explicit failure on the absent path. A pass recorded before deletion has the same parent digest and gets the same credit. The check also treats Git errors, including exit 128 for a path beyond a symlink, as proof of coverage. Record which failed paths the pass actually bound. Require an explicit passing hash or `ABSENT` for an omitted path, and add a deletion regression using a directory-only ignore rule. [model.py:193](<repo>/tools/imce_os/model.py:193) · [ops.py:760](<repo>/tools/imce_os/ops.py:760)

2. **A seal can adopt a directory created after the pass.** Remove a tracked subtree without staging the deletions, record a pass on its parent, then recreate the empty directory. `git ls-files -s` still lists the deleted children. `covers` credits those entries even though none contributed to the parent hash. In a read-only simulation, both parent digests stayed equal, the declared input changed from `ABSENT` to the empty-directory digest, and `seal_claim` accepted it. Bind the declared directory’s digest at run time, or require it as an explicit tested path when no live entry establishes coverage. [model.py:191](<repo>/tools/imce_os/model.py:191) · [ops.py:598](<repo>/tools/imce_os/ops.py:598)

3. **The link regression does not exercise its stated setup.** The fixture puts `time/target.cc` outside the tested parent `core`. `_not_owned` excludes only outputs nested under that parent, so both `core` and `core/src` follow the target. The test also leaves the target unchanged. Put the other node’s output inside the tested parent and outside the declared directory. After recording the pass, change the target and assert that the parent’s owned hash stays equal, the declared directory’s hash changes, and sealing refuses. [test_imce_os.py:2381](<repo>/tests/os/test_imce_os.py:2381) · [ops.py:70](<repo>/tools/imce_os/ops.py:70)

### NON-BLOCKING

- The cache filter now runs inside Git checkouts too. A parent result cannot cover a force-tracked `core/__pycache__/groups.json`, although the parent hash includes it. Apply the fallback cache filter only outside a checkout. [model.py:182](<repo>/tools/imce_os/model.py:182)
- `_as_written` distinguishes the reported YAML date from its quoted string, but gives malformed `inputs: 7` and `inputs: [7]` the same representation. Preserve the outer YAML type as well. This requires a hand-authored malformed claim. [ops.py:180](<repo>/tools/imce_os/ops.py:180)

All three claims hold **as stated**. Validation exited 0, and I independently matched all 27 baseline modules to contexts. The saved suite reports 217 passing tests and retains the listed refusal cases. The recorded push and pull-request CI jobs passed all four required checks. I verified the source hashes, tested hashes, claim specifications, and prerequisite bindings of all three cited records. I used the recorded full-suite run and modified no files. The committed delta stays within CTX-OS outputs and records, with no weakened test or engine-layer change.

VERDICT: return
