# IMCE development operating system

This page defines how IMCE is built. Together with `research/` it replaces
every earlier plan, guide and unit file. It applies to every agent and every
session. If another document disagrees with it, this page wins.

## 1. The idea

The engine is too large for one mind or one session. It is built the way a
sheaf assembles global data from local data.

| Concept | Object in IMCE | Where it lives |
|---|---|---|
| Open set | **Context** (a node): one bounded question with inputs, outputs, acceptance and exclusions | `research/contexts/CTX-*.yaml` |
| Restriction | **Brief**: only the state one node needs, each source hashed | `tools/imce-os context build CTX-…` → `.ai/generated/` |
| Covering | **Cover**: for a gate, every requirement mapped to the nodes that deliver it | `research/covers/COV-M*.yaml` |
| Agreement on overlaps | **Overlap**: declarative compatibility checks between two nodes' interface files | `research/overlaps/OVL-*.yaml`, `research/interfaces/*.json` |
| Local section | **Claim** backed by **evidence**: a bounded statement with hashed test, review, benchmark or device results | `research/claims/`, `research/evidence/` |
| Gluing | **Glue manifest**: a node is complete only when its claims are verified and fresh and its overlaps agree | `research/glue/CTX-*.json` |
| Gate | A cover whose members are all glued, fresh and compatible | `tools/imce-os cover M1` |

The analogy organises the work. It proves nothing about the mathematics.
"Glued" means the declared checks passed on recorded evidence, not that the
code is correct in every case.

Two consequences matter in practice:

- **Local work, global consistency.** Agents work in parallel on
  different nodes with small briefs. Consistency between them is not left
  to memory: it is a set of overlap checks on interface files, evaluated
  when both sides exist.
- **Freshness.** A claim stores the hashes of its inputs. When code,
  evidence or the node definition changes, the claim becomes stale, the
  node's gate fails, and the scheduler puts re-verification first.

## 2. Objects

**Context.** `status` is `planned`, `active`, `review`, `glued` or
`blocked`. `inputs` are nodes that must be glued first. `outputs.paths`
are the only paths the node creates or changes, apart from its own
`research/` records and `docs/STATUS.md`. `acceptance` items are the
specification. `required_evidence` defaults to `test` and `review`.
`exports` optionally narrows what the node exports to the nodes that take
it as an input: its own output paths, or `path#section` for one Markdown
section of an output file (default: every output). Another node's result
or review that names a path inside such a node's output binds only the
exports at or under it, unless the path is missing, has no export at or
under it, or holds another node's output: then it binds the path as
named. `gate`, `days` and
`title` are scheduling: they are left out of the context's content hash,
its claims' fingerprints and its review subject, so moving a node to
another gate reopens nothing.

**Claim.** `context`, the `acceptance` item it discharges, a one-sentence
`statement`, `status` (`proposed`, `verified`, `refuted`), `inputs` (the
paths whose content the claim is about, usually the node's outputs), and
`evidence`. `tools/imce-os claim seal CLM-…` records the input hashes.
Plan data (`research/contexts`, `research/covers`, `research/project.yaml`)
is never bound by a claim (lead decisions of 2026-12-24): validate checks it
on every change, and a claim binds its own context through its fingerprint.
One rule applies at one point: validate refuses a claim input, context
reference, export (declared, or an output exported by default) or seal key
that resolves onto plan data, passes through a symbolic link or is not in
normal form; `evidence add` and `claim seal` refuse claims whose inputs or
context references break it, and `claim seal` one citing a result whose
tested path breaks it. A result that names a directory around plan data
binds the rest of it, as for a shared path.

**Evidence.** Recorded only with `tools/imce-os evidence add`. Fields:

- `type`: `test`, `review`, `derivation`, `benchmark`, `reference`,
  `build`, `device` or `decision`;
- `by`: the agent or runner that produced it (`ci`, `claude`, `codex`,
  `claude-reviewer`, `lead`);
- `verdict`: `pass` or `fail`;
- `commit` and `command`;
- `sources`: for a run's result, its raw output with the SHA-256 of its
  bytes (equal to `sha256sum`), its size and a short excerpt (the at most
  20 lines that state the result); for a review or a decision, the report
  under `research/evidence/files/` and its SHA-256 (see "Raw output");
- `tested_inputs`: the hashes of the code and data the result is about,
  taken when it is recorded.

A claim can be sealed only when the content of its inputs still equals
what its passing results tested. Results are re-run after a change, not
re-sealed. A failed result is recorded as `fail`, never deleted, and an
evidence record is never overwritten. A review alone never discharges an
acceptance item: every claim needs a passing non-review result. A claim
may cite only evidence whose `supports` names it, so write the claim (as
`proposed`) before its evidence, and seal it after the review is attached.
Every node needs a passing independent review whatever its
`required_evidence` says. A review's report must end with exactly one line
`VERDICT: accept` or `VERDICT: return`, and it must agree with the
recorded verdict.

**Shared paths.** `shared_paths` in `research/project.yaml` (`NOTICE`,
`notices`, `CHANGELOG.md`, `docs/STATUS.md`, `docs/dependencies.json`,
`.github/workflows`, `.gitignore`) may be edited by any node, for its own
entries only. A node that copies code writes its notice entry to
`notices/<CTX>.txt`, in the form of the entries in `NOTICE`; the files
under `notices/` are part of the notice, and H2 assembles them into the
distributed `NOTICE`. `NOTICE` itself keeps the entries written before
`notices/` existed, so a new copy does not change a file that earlier
nodes' results name. They are never a node's output. A claim that is about a
shared path names it (or a path inside it) in its evidence's `--tested`;
freshness then covers it. Only that binds it: when a node hashes a
directory, the shared paths inside are left out (see "Ownership of
outputs"), so one node's entry in a shared file does not reopen another
node that tested the directory around it. In `docs/dependencies.json`
each entry of `providers` declares the nodes its `consumer` names (one
`CTX-` ID at least, each a context; `validate` checks it), and a node's
result binds the file without the provider entries of other nodes (lead
decision of 2026-12-27): adding or changing a provider entry stales only
the nodes that declare that provider. Every record that hashed the file
plainly before that decision (a result, a seal, or a review subject of
either formula) counts while a version with that hash shows the node the
entries it sees now, among the versions that Git's path-limited log of
HEAD lists with merge diffs (`git log -m`, default history
simplification). `main` is squash-only, so there that is every committed
version; a side branch that simplification prunes is outside this rule.

**What evidence is bound to.** When a result is recorded the tool stores,
next to the source and tested-input hashes, the specification of each
claim it supports (statement, acceptance item and its text, inputs,
claim dependencies) and the export digests of the node's inputs (what
each input's glue manifest records it exports). A result stops counting
when any of these changes: a new acceptance text, a changed claim or a
prerequisite whose exports changed all require the result to be produced
again; re-gluing a prerequisite with the same exports does not. Records
made before 2026-12-23 bound glue manifest hashes and structural context
hashes (scheduling included); each counts exactly when the content it
bound is unchanged: the exports at the bound manifest (found in the
history of HEAD) equal the input's exports now, and the bound context is
a committed version that differs from the current one only in
scheduling. An earlier review counts while the current claims and the
results recorded up to it reconstruct its subject; a page another node
exports from may be taken as committed at the review's commit when its
exported sections are unchanged. What `validate`, `status`, `next`,
`cover`, `glue`, `claim seal` and `evidence add` decide depends only on the
checked-out tree and on history reachable from `HEAD`, so a single-branch
clone answers as the development machine does: a commit outside that
history (a squash-merged and deleted branch) is read from no Git object,
even where this clone still holds it, and a name, an abbreviated object
ID or the ID of a tag object never counts as a commit. The file digests the rules above need at such
commits are kept in `research/history/unreachable-digests.json`, written by
`tools/imce-os history record` from the objects while they exist, each with
the raw commit object whose ID it names, so every clone can check that the
entry names a commit; `tools/imce-os history check` recomputes every entry
from the objects, and `validate` checks the file's format. An entry that cannot be recomputed is left out, and a record
that needs it does not count. A passing result cannot be recorded while the node's
inputs, or the claims its claims depend on, are not sound, or while its
outputs hold content in a planned later node's subdirectory. Raw output
lives under `.imce-evidence/` and reports under `research/evidence/files/`,
and every record names the claims it is about. A failing result is an unresolved counterexample until a
later passing result of the same type, command and `--config` (for
example `gcc-15`, `clang-21`, `cuda-sm86`), on the current claim
specification, prerequisite manifests and tested content, and tested on
at least every path the failure was inside the claim's scope (its
declared inputs and the node's outputs), each by name, and every scope
path inside a directory the failure tested, is recorded. A path outside
the scope is not what the claim is about, so the pass need not test it.
When the node replaced the failure's command (a workflow or preset that
no longer exists), the claim's `retired_failures` names the failure, a
passing successor of the same type about the claim that meets every
condition but the command and `--config`, and the reason; the review
subject holds this list, so the independent review judges each
successor (a review under an earlier subject formula does not count for
such a node), and a glued manifest binds it. A named failure is resolved
only by its named successor, even when an ordinary rerun exists. Tested
content is judged as the node hashes it (see "Ownership of outputs"): a
later node's output below a tested path does not reopen the failure, even
when the pass ran with it present. A change of that output makes the
later node's own integration result stale, so that node proves the
aggregate again; the gate proves it with its whole-tree result. A path
that no longer exists is recorded as verified absent, so a result can
prove an obsolete file is gone, and a claim citing it seals and stays
fresh while the path stays absent;
until then the claim cannot be sealed or count for gluing, and claims
that depend on it are stale. A claim may depend only on claims of its own
node's (transitive) inputs; claims of one node are verified together and
do not depend on each other. A context's lifecycle (`status`, `implementer`, `blocked_reason`) lives
in `research/lifecycle/<ID>.yaml`, written by `tools/imce-os context`
(absent means planned); a manifest that carries those fields is invalid.
A manifest is content byte for byte, so every comment, line ending and
mode counts, and gluing changes none of it. Files the tool rewrites as
work proceeds are bookkeeping, checked by `validate` on every command and
not content a result tests: the lifecycle files, evidence records, claim
files, glue manifests, the run log and `docs/STATUS.md`. A claim is bound
by its own specification instead (every record pins it, and a seal pins
its inputs), so neither citing a result, recording it, nor another node's
new or reworded claim outdates a result. A result cannot name bookkeeping
as tested, and glue and gates refuse while any file under
`research/evidence/files/` is not pinned by a record (a report is unpinned
only until it is recorded). The whole-tree digest includes the lifecycle files, claim
bookkeeping and evidence, but not the gate receipts, glue manifests, run
log or status page. A gate also fails while a later node's output inside
a covered build has content but its node is not glued and sound
(`unreviewed_extensions`; a link counts as content even when its target
is gone), so a blocked or returned extension cannot ride on its parent's
gate, and `next` does not offer such a gate. `run begin` hashes raw bytes
but skips bookkeeping and raw output, so saving a result does not change it; it
also binds every claim's specification (its owner and its inputs as
written included) and every node's prerequisites (IDs, export digests and
health: every report about their claims intact), so a result is
recorded against them as they were when it ran. Tested paths and claim
inputs are repository paths in normal form. A claim input is not a link,
lies behind none and is not bookkeeping (another claim is a dependency,
`depends_on`, bound by its seal); `validate`, `evidence add` and `claim
seal` refuse a bad one. A result covers a claim input, and a pass resolves
a failure, only for the paths it names with `--tested`: a directory's hash
need not bind a path below it as that path's own hash does (Git-ignored
files, other nodes' nested outputs, links, deletions), so coverage is
never inferred. A blocked node's work is kept on a `blocked/<CTX>` branch, which reserves
no lane. A shallow clone is refused like a sparse checkout (history scans
need every commit; CI checks out with `fetch-depth: 0`), and so is a
repository with submodules: a pin does not fix a submodule's working
files, skipped checkouts or links, so third-party code is vendored as a
copy with attribution and a notice entry (`notices/<CTX>.txt`). The last gate's checks scan
history, so its pass counts only while its run's commit is an ancestor of
HEAD and every later commit is an ordinary commit changing only gate
receipts, glue manifests, the run log or the status page
(`history_covered`); a run on a branch that was squash-merged is therefore
repeated on the merged commit. Only the last gate's own runs speak for it
(an earlier gate's pass neither opens it nor clears its failure), and
`gate begin` prints `<tree digest>@<commit>`: recording checks both, so a
receipt names the commit it scanned; it refuses a working tree that
differs from that commit outside receipts, glue, run log and status page,
so checks reading Git objects and checks reading files see the same
content (renames count as deletion plus addition, here and in the history
check, which reads each later commit's NUL-delimited names verbatim).
Reports keep their bytes in Git (`research/evidence/.gitattributes`,
owned by CTX-OS and hashed as content, marks them `-text`); recording
refuses a report that is a link, ignored by Git, or one whose line endings
Git would convert on commit, and raw output that is a link or not ignored. Only `ENOENT` is a verified absence: a path
whose route hits a file or a loop hashes as `untraversable:<errno>`, for
named paths and for links alike. A named link also binds where its parent
directory really is, so replacing the parent with a link to a sibling is a
change. Review reports are saved under `research/evidence/files/`. A node result tests the working tree; a node check that reads
Git objects archives a snapshot of it (`git stash create`) rather than
`HEAD`. A link hashes by its text, its
resolved in-repository route (walked as the kernel walks it: a route through a missing
directory or a file is `untraversable` even if `..` would skip it) and its target's
content, so retargeting an
intermediate link is a change; a named file reached through a linked
parent binds that route too (a plain file still hashes to its
`sha256sum`). A link whose
target is bookkeeping counts by its text only in non-raw hashes and in
`run begin`. Files a record pins are not claim inputs: their SHA-256 in
the record is what counts. Hashes of code include the executable bit,
symbolic links (by their target text and, for a target inside the
repository, its resolved route and content) and nested `build` directories. In a Git
checkout a directory hashes the files Git lists (tracked or new and not
ignored); a sparse checkout is refused. The decisive review is the latest one: a
`return` recorded at the same time as an `accept` wins. It must be by
someone other than the implementer, support every claim of the node and
name, in its report and its record, the node's current review subject
(`tools/imce-os context subject CTX-…`, also printed in the brief): a
digest of the context with its acceptance items (scheduling left out),
every claim specification, and the content of every output and of every
declared claim input. Results are not part of it: the tool checks
mechanically that every cited result is on the current content and
specification, so recording the test round of an accepted review, or
re-running a test on unchanged content, needs no new review. Its
`--tested` must cover every output. Every review, including a return, names the claims it judges. A
review report is recorded once and never cited as a test result.

**Ownership of outputs.** Two nodes may declare nested output paths only
if the earlier one is a (transitive) input of the later one, and only
with the later path inside the earlier one: a later node extends a
module in its own subdirectory, which the earlier node's code discovers.
The later node owns that subdirectory; it is excluded from the earlier
node's hashes, so extensions never invalidate the earlier node, and the
earlier node cannot record results or glue while a planned later node's
subdirectory already has content. The extension must prove the aggregate:
it needs a passing integration result whose `--tested` names the earlier
node's whole output itself, not a directory above it (for example the full build with every discovered
module). When a node hashes a path, other nodes' subdirectories in it
count only if they belong to the node or its inputs, so an integration
result does not go stale when an unrelated sibling is added; the sibling
proves the aggregate again with its own integration result. Shared paths
inside it count only when named themselves (see "Shared paths"). Any other edit of an earlier node's file makes that node
unsound until it is re-verified with new results and a new review. Paths
are written in normal form (no `./`, no trailing `/`).

**Gate result.** A gate passes once a whole-tree result latched it: the
full suite run on the merged tree, recorded with `evidence add --gate M…
--begin <digest>`, where the digest is taken with `tools/imce-os gate
begin M…` before the first check and must still hold when the result is
recorded. A passing result records the membership of its gate's cover and
of every earlier gate's, and latches each gate whose current members it
covered: a gate that passed stays passed, whatever changes later or
fails later, until a node is added to its cover. A result recorded
before 2026-12-23 recorded no membership and latches nothing. A later regression is
found by the next gate's whole-tree run and repaired through
`gate-repair`. The digest covers every
file Git tracks, names included (an earlier suite may read what a
later node adds, and the release ships files no node owns), without the
whole-tree receipts under `research/evidence/files/gates/`, glue
manifests, the run log, `docs/STATUS.md` and the root caches, raw output
and build output: one fixed input set for every run, so runs are always
comparable. A whole-tree run's raw output is saved under
`.imce-evidence/gates/`.
Take it on a clean checkout. Lifecycle files count here, and a regular
file is never skipped for its name. A link counts by its target text and, inside the repository, by its
target's content; in this digest, which hashes every tracked file
itself, a link counts by its target text alone, so nothing untracked or
excluded behind it counts. A claim's specification includes the text of the
context's reference sections (parsed by CommonMark's rules for line
endings, fences and ATX headings, so a `#` comment in a code block does
not end a section), so changing a referenced table needs
new evidence. The digest uses Git's list of tracked files (untracked and
ignored ones skipped, Git's own entry never counted), so it is the same in
every worktree and an untracked file does not change it; `gate begin`
still refuses untracked files that are not ignored, so a suite never runs
on content outside the commit. The staged change, after every generated file, is secret-scanned
last before any commit to be integrated; a hit replaces the receipt with a
redacted failing run. The history scan is repeated on the merged release
commit before the tag. It is content-addressed, so for every gate but the last a run on a branch
rebased on `origin/main` (the merge candidate) counts after the merge as
long as nothing else changed; the last gate also needs its own run on the
current history (see above). The latest release run on the current tree
decides the last gate (a failure wins a tie). A failing run on the
current tree for the earliest gate without a latch makes `next` offer
`gate-repair`. The release archive excludes
`research/` (export-ignore), so recording evidence never changes it. This checks
what node-level results cannot: siblings developed in parallel, merges,
and the exact payload a release ships. `next` offers the run (`gate`)
only for the earliest gate without a latched pass, once every member of
its cover is glued and sound.

**Raw output** (lead decision of 2026-12-24, third). A run's raw output
(test, build, tool and device logs) is not kept in the repository. It is
saved under `.imce-evidence/` (untracked and ignored by Git; a whole-tree
run under `.imce-evidence/gates/`) and may be deleted at any time; the evidence binding rule 9 protects is the
record, not this file. `evidence add` refuses a non-document result anywhere else, and keeps in
the record the output's SHA-256, its size and its excerpt: the last at most
20 non-blank lines that name a result word (pass, fail, error, ok, tests,
summary, total and the like; the last lines when none does), each cut at
240 characters, with terminal control sequences removed and the
repository and home directories shortened to `<repo>` and `~`. No check
reads raw output: `validate`, `glue`, `status`, `next`, the gates and the
seal decide on the record alone, so deleting `.imce-evidence/` changes no
answer. Raw output is reserved like bookkeeping: a result cannot name it as
tested, a context output, claim input, reference, export or overlap
operand cannot lie in it (an overlap operand must be a link-free path in
normal form), a link whose route enters it counts by its text
alone, Git must not track it (`validate` refuses a
tracked file there, `evidence add` a tracked source) and the queue saves
into it only through plain, ignored directories. A review or a decision is
never a whole-tree run. A record is still bound to its command,
configuration, verdict, commit and tested digests as before. Documents stay tracked under
`research/evidence/files/`: review reports, which later reviews cite, and
recorded decisions. A record that existed at the migration may name a raw
output under `research/evidence/files/`; those files were removed, and the
record stays valid by its recorded digest. Only the records, paths and
digests listed in `research/history/raw-output-migration.json` may do so
(every non-document record committed when the files were removed, four
CTX-F-RANDOM records made after the decision included); a file still
present at such a path must keep its pinned bytes. The secret scan applies to the record
and its excerpt (`evidence add --dry-run` prints both). Accepted loss: a
recorded verdict can no longer be checked against its full log.

**Migration.** A node's optional `migration` list names paths it edits or
removes once, outside its outputs (for example the retired plan files
removed by CTX-OS). Gluing does not require them to exist.

**Interface file.** `research/interfaces/<name>.json`: the machine-readable
facts a node promises to its neighbours (versions, sets of names, reference
digests, parity results). Overlaps compare them. Checks: `value_equal`
(optionally with a tolerance, or `format: sha256`, which also requires both
sides to be SHA-256 digests), `value_is` (typed equality to a constant),
`contains`, `set_equal`, `digest_of` (a stated digest equals the content
hash of a path), `content_hash_equal`, `file_exists`, `claim_verified` and
`context_glued`. A missing operand is `pending`; a gate needs every check
to `pass`.

**Run log.** `research/runs/<CTX>.jsonl` (one file per node),
`gate-<M>.jsonl` for whole-tree runs and `other.jsonl`: every start,
status change, result, seal and glue, appended by the tool, so branches
working on different nodes never append to the same file. The monthly
files of the earlier layout are kept and read.

## 3. Life of a node

1. **Pick.** `tools/imce-os next` lists the work: repairs of glued nodes
   that are no longer sound (upstream first, and only once their own
   inputs are sound), then active nodes, then planned nodes whose inputs
   are glued and sound, by remaining critical path.
2. **Start.** Branch `ctx/<lower-case id>` from `origin/main`, run
   `tools/imce-os context active CTX-… --implementer claude`, commit
   and push the branch at once. The pushed branch reserves the node for
   this lane.
3. **Restrict.** `tools/imce-os context build CTX-…` and read the brief
   in `.ai/generated/`. Read further files only when the brief points to
   them.
4. **Specify tests.** Write the acceptance tests first, from the
   acceptance items and the references. Expected values come from the
   references, exact solutions or independent scripts.
5. **Implement** inside `outputs.paths`, following
   `docs/CODING_STANDARD.md` and `docs/DOCUMENTATION_STANDARD.md`.
   Write the node's interface files.
6. **Evidence.** Write one claim per acceptance item, with its `inputs`,
   as `proposed`. Run each test, save its output under
   `.imce-evidence/<CTX>/` (untracked) and record it at once with
   `tools/imce-os evidence add … --supports CLM-…`, before anything else
   changes the tree.
7. **Independent review.** A reviewer that did not implement the node
   reviews the committed diff against the acceptance items. Use
   `tools/imce-os review` (Codex, read-only, with a watchdog) when Codex is
   available; the review is incremental (the diff since the last reviewed
   commit and the previous findings) and reports every blocking defect in
   one pass (`.claude/skills/imce-dev/SKILL.md`, step 5). Otherwise use a
   fresh Claude subagent that receives only the brief and the diff. Record the
   report as evidence of type `review` whose `--tested` covers every
   output. A `return` verdict sends the node back to step 5. Once the
   latest review accepts, set the claims `verified` and seal them.
8. **Glue.** `tools/imce-os glue CTX-…`. It refuses with every blocker,
   for example a missing claim, stale evidence, self-review or an overlap
   that does not pass against an already glued partner (a partner not yet
   glued meets the overlap at its own glue, and covers require every
   overlap to pass). Fix the blockers. Never edit the checks to pass them.
9. **Integrate.** Commit, push, open the pull request and merge it once CI
   passes. Delete the branch. CI regenerates `docs/STATUS.md` on `main`
   after the merge; a node branch never commits it.

**Recorded test runs execute on the remote test host through the
runner** (lead decision of 2026-12-27). Take `B=$(tools/imce-os run begin
--tested <path>…)`, then run `tools/imce-os remote run --log
.imce-evidence/<CTX>/<name> --tested <the same paths> --begin "$B" --cmd
"<command>"`. The runner refuses a tree that differs from `HEAD` for the
tested paths and a `--begin` the tested inputs no longer digest to. It
pushes `HEAD` over ssh to a bare repository on the host and stages the
local dependency archives (the cache the presets read,
`~/.cache/imce/dependencies`) for the run, since the host holds no GitHub
credentials. Under a lock on the host (one run at a time per remote root)
it checks out exactly that commit in a work tree cleaned except for
`build/` and `.imce/`, installs the archives by content into the host's
cache, puts the host's toolchain on `PATH`, and writes a header naming the
host, the commit and the compiler, CMake and Doxygen versions. There it
computes the `run begin` digest, which must equal `B`, runs the command,
and computes the digest again, which must still equal `B`: a command that
changed its own inputs gives nothing to record. The output streams into the
new, ignored log, and the runner exits with the command's own status. Exit
255 with a closing note is a failure of the runner (settings, ssh, copy,
checkout, a differing digest, a missing closing line), not a result.
Record the result with `evidence add --begin "$B"` and with `--cmd` and
`--config` the same command and configuration as a local run, so earlier
records and the identical-command rule for resolving a failure stay as
they are, and nothing is re-taken. Commit records before the next remote
run, because the host computes the digest from `HEAD`. Settings come from
the environment or the untracked `.imce/remote.env` (`IMCE_REMOTE_HOST`,
`IMCE_REMOTE_ROOT`, `IMCE_REMOTE_PATH`, `IMCE_REMOTE_JOBS`, and for device
and toolkit runs `IMCE_REMOTE_DEVICE_WRAPPER`). Nothing host-specific is committed, and
the log writes the remote root as `<remote>`. Before the command the
runner runs each tool pinned in `cmake/toolchain.json` at that commit
(`host`, and `device` for a device run) with its pinned probe arguments,
and fails (exit 255) unless the tool's standard output holds the pinned
line exactly, so no record carries another toolchain. A helper where the
command runs only captures the probe's output and status in files; the
runner's own Python decides on those bytes (printable ASCII, tab and LF
only, exit 0, one line equal to the pinned line), so no shell text tool
takes part. The pins detect drift of the host toolchain (a changed or
missing tool); they assume that the wrapper runs its arguments and passes
on their exit status and that the host is not adversarial, and claim no
resistance to a host or wrapper that forges output. `--configure-env
CXXFLAGS=…` exports compiler flags to the command (for the CI image's
`-march=x86-64-v3`) and the header names them; what the command does with
them is the command's business (CMake reads them only for a new cache, so
such a round configures with `--fresh`), and the record's `--config` says
so. Device runs also execute on the test host (M1 layer-end change):
`remote run --device` runs the command and the toolchain probes inside the
host's GPU wrapper, takes three samples of every GPU (each kept in a file
and checked byte for byte) and runs on the
lowest-numbered GPU idle in all three (utilisation 0, at most 512 MiB in
use; restricted to `IMCE_REMOTE_GPU` when set). When none is idle, it
takes the lowest GPU listed in the untracked setting
`IMCE_REMOTE_GPU_SHARED` (comma-separated indices; user decision of
2027-01-03) whose utilisation is 0 and whose free memory is at least
16384 MiB in all three, beside the processes already on it, and fails
otherwise: it never takes a GPU that is computing, nor an unlisted busy
one. The header names the GPU and its driver and, with that setting, the
rule that chose it (for a shared GPU, the memory in use in each sample).
`remote run --toolkit` runs the command, the probes and the pin checks
(`host` and `device`) through the same wrapper, each wrapped call as
`env CUDA_VISIBLE_DEVICES= <call>` inside it, with no GPU sampled, so a CUDA configure and build
needs no idle GPU; the runner does not inspect the command, and what it
guarantees is that no CUDA device is visible to it. Its header says
`device: none, toolkit only`, and `evidence add --type device` refuses
such a log: a toolkit run is never device evidence. A claim
taken this way names the environment of its evidence (for example "on the
remote test host", and for device evidence the recorded GPU).

**Builds and tests run one at a time** on the machine. Sessions may write
code in parallel, but with more than one lane a session does not run a
build or a test round itself: it commits, submits it to the serial queue
(`tools/imce-os queue submit --config <name> --tested <path>… --cmd
<configure> --cmd <build> --cmd <test>`) and meanwhile does work that needs
no build (the review of the same commit, records, writing). One runner per
machine (`tools/imce-os queue run`, started and stopped by
`tools/autodev.sh`; its lock and its queue, under `/var/tmp/imce-queue`,
depend on neither the repository nor the home directory) takes the
requests of every repository on the machine in submission order, at low
CPU and I/O priority, in its own clean worktree of the repository at
exactly the requested commit, keeping its `build/` and `.imce/` between
requests and passing `IMCE_TIDY_JOBS` on. The commands of a request run as
one shell expression (joined with ` && `), which is the command the result
records. Every process of a running request inherits an environment mark;
the runner ends every marked process after the command and before any
attempt, so a request cut off by a restart or a killed runner runs again
from the start only after every process of the earlier attempt has ended
(a process that replaces its whole environment, or makes it unreadable,
escapes the mark). Each
attempt writes a new output file, published once its processes have
ended. Before the
commands the runner takes the digest `run begin` takes, and it saves the
output, the exit status, the commit and the toolchain. The lane copies the
output into its evidence with `tools/imce-os queue result <id> --save
.imce-evidence/<CTX>/<name>` and records it with `evidence add
--begin <the runner's digest>`, which refuses it when the tested content,
the claims or the prerequisites in the lane's tree differ from what the
runner ran; a run that changed its own inputs gives nothing to record. The
verdict is the commands' own outcome. The queue keeps its files outside the
checkout, under `/var/tmp/imce-queue`, which a restart keeps;
`IMCE_QUEUE_ROOT` moves it only to isolate the queue's own tests, and
sessions never set it. With one lane a session may run its
builds and tests directly, recorded ones through the remote runner. Codex only reviews; it never runs a build or a
test.

CI runs only at milestones, which keeps its cost down: on pull requests
that are not drafts, on pushes to `main`, and when started by hand
(`gh workflow run <workflow> --ref <branch>`), for example for the CI
result a node's glue needs. A push to a node branch is a backup and runs
nothing; a newer push to a pull request cancels its older runs.

## 4. Autonomy

The development loop runs without a person in it. The lead watches
`docs/STATUS.md` and `research/runs/`, and can stop the loop with the file
`.imce-stop`.

- **Continuous.** `tools/autodev.sh` starts one Claude Code iteration
  after another (`/imce-dev`). Each iteration takes the top item of
  `next`, carries it as far as it can, records the state, and exits. The
  next iteration resumes from the files. No iteration depends on chat
  history.
- **Parallel.** Up to `parallel_lanes` nodes may be active at once, each
  on its own branch and worktree, when their output paths do not
  overlap. Their builds and tests go through the serial queue
  (section 3).
- **Never idle.** If a node cannot proceed, mark it blocked
  (`tools/imce-os context blocked CTX-… --reason "…"`) with the exact
  missing input, then take the next ready item. Block only for something
  that no agent can produce. Two failed repair rounds on the same blocker
  are reported in the run log and the node is blocked.
- **Lead inputs.** Spending money or opening accounts, external
  agreements, relicensing, making the repository public, and moving a gate
  date. A node that needs one is blocked with that reason. Every other
  decision is taken by the agents from evidence and recorded as an ADR in
  `docs/decisions/`.

## Binding rules

These rules are compiled into every brief. Do not work around them.

1. **Evidence before claims.** A node is complete only when
   `tools/imce-os glue` accepts it. Never write a passing verdict for a
   test that was not run. Never edit a glue manifest, a sealed hash or an
   overlap check to make a node pass.
2. **Independent references.** Expected values come from exact solutions,
   independent quadrature, the reference scripts in `benchmarks/references/`
   or pinned exports. They never come from the code under test.
3. **Never weaken a test.** Do not skip, loosen or delete a test to make a
   change pass. An unexpected skip is a failure.
4. **Independent review.** The reviewer of a node is never its
   implementer. A review is saved as evidence bound to the reviewed
   commit.
5. **Stay in the node.** Change only the node's `outputs.paths`, its
   records in `research/` and its own entries in the shared paths. A needed change elsewhere
   becomes its own node or reopens the owning node, which makes its
   claims stale.
6. **Layers.** `foundation` < `kernels` < `solvers` < `engine`. A layer
   includes and links only layers below it. Applications use only the
   public `Solve` entry, the CLI and the job directory. Device code
   follows ADR 0012: only `foundation/` may include vendor headers, call
   vendor APIs, manage device resources or launch device execution; other
   layers define device-callable code only through the portable
   annotations and the `ParallelFor`/`ParallelReduce` interfaces that
   `foundation` exports, and their translation units may then be compiled
   by the device compiler; a CPU-only build compiles every layer without
   any vendor toolkit and is required in CI.
7. **Engine invariants.**
   - Only evidence from the realised solve establishes that a target is
     met (R8).
   - The normal path never reads a reference (R9).
   - Every cost counts (R10).
   - The periphery never changes numbers (R11).
   - AI can be switched off (R12).
   - Estimators follow E1–E5 of `docs/mathematics/error-and-cost.md`.
8. **Dependencies.** No third-party dependency outside
   `docs/dependencies.json`. No build dependency on any `asc-*` or `Mde*`
   repository. Copied code keeps its attribution and is listed in the
   notice: the copying node's entry is `notices/<CTX>.txt` (see "Shared
   paths").
9. **Safety.**
   - Never commit secrets.
   - Never rewrite or force-push `main`.
   - Never delete another node's evidence.
   - Device runs record the commit, toolchain, GPU and command.
10. **Honest status.** Blocked, failed and negative results are recorded
    as they are. A gate date is a target; a slipping forecast is reported
    in `docs/STATUS.md`, not hidden.

## Numeric domain

Lead decisions of 2026-12-24 (third) and 2026-12-27. This rule binds every
node started after the first; it is compiled into every brief next to the
binding rules. Glued nodes and nodes already active then are not reopened
for it.

- **Domain.** A numerical claim holds for finite inputs that are zero or
  of magnitude in [2^-500, 2^500] in double precision and [2^-60, 2^60] in
  single precision, unless the node's acceptance states another domain.
- **Outside the domain.** Where the check costs O(1) per call (scalar
  parameters, sizes, small fixed-size inputs) the routine refuses with a
  status, and each refusal has one test. The contents of arrays are a
  documented precondition and are not scanned: the result there is
  unspecified but memory-safe.
- **Intermediates.** A claim about in-domain inputs holds barring
  overflow or underflow of intermediate quantities. Where an intermediate
  overflows or underflows, the result is unspecified but memory-safe;
  range-safe or scaled evaluation is not required.
- **Accuracy.** Results are backward stable, not exact.
- **Review.** A review counterexample outside the domain is non-blocking,
  and so is a counterexample that relies on an intermediate overflow or
  underflow.

## 5. Commands

| Command | Use |
|---|---|
| `tools/imce-os validate` | Structural check of the whole state (CI) |
| `tools/imce-os next` | Work to take next |
| `tools/imce-os status --write` | Regenerate `docs/STATUS.md` (CI does it on `main` after a merge) |
| `tools/imce-os review CTX-… [--notes F] [--since C]` | Independent Codex review from the tool's prompt template |
| `tools/imce-os context build\|blockers\|active\|review\|blocked\|planned CTX-…` | Restrict, inspect or change a node |
| `tools/imce-os claim seal CLM-…` / `claim stale` | Seal a claim / list stale claims |
| `tools/imce-os overlap [OVL-…]` | Run overlap checks |
| `tools/imce-os glue CTX-…` | Glue a node |
| `tools/imce-os cover M1` | Check a gate; it also rechecks every earlier gate |
| `tools/imce-os gate begin M1` | Digest of the gate tree, taken before a whole-tree run |
| `tools/imce-os run begin --tested core` | Digest of a node run's inputs, taken before the command; `evidence add` of a node result requires it as `--begin` and refuses it if the inputs changed |
| `tools/imce-os evidence add EVD-… --type … --by … --verdict … --cmd … --source … --tested … --supports …` | Record a result (`--dry-run` prints the exact record without keeping it, for the secret scan) |
| `tools/imce-os queue submit\|status\|wait\|run\|result` | The serial build and test queue (section 3) |
| `tools/imce-os remote run --log … --tested … --begin … --cmd …` | Run one recorded test command on the remote test host at `HEAD` (section 3) |
| `tools/imce-os history record\|check` | Write or recompute the ledger of digests at commits outside the history of `HEAD` |
| `tools/autodev.sh` | Run the autonomous loop and the queue's runner |

Exit codes: 0 success, 1 a check failed (invalid state, failed overlap or
gate), 2 refused or malformed input, 3 stale claims present (`claim stale`
only). Anything else is a crash of the tool.
