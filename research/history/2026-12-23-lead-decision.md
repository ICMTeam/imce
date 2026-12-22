# Lead decision of 23 December 2026: full scope, layer order, process repair

Recorded by the lead's session on 23 December 2026 from the lead's answers
in that session. It is the instruction for the repair branch
`ctx/repair-2026-12-23`, which reopens CTX-OS and then CTX-BUILD, and for
every later node.

## 1. Plan (already on this branch)

The plan is `docs/PLAN.md` v3.0 with `research/project.yaml`,
`research/contexts/`, `research/covers/` and `docs/architecture/modules.csv`
as committed on this branch. The lead decided:

1. One plan in layer order from M0, old and new nodes merged: M0
   foundation, M1 to M4 kernels, M5 solvers, M6 engine, M7 applications,
   M8 release. A node takes inputs only from its own or an earlier gate.
2. Scope comes before dates. Gate dates are forecasts and are estimated
   again at every gate. Nothing is cut to meet a date.
3. Every discretisation and solver in 1D to 3D.
4. In scope beyond the reference repositories: solver acceleration and
   adaptivity, multiscale methods, uncertainty quantification,
   optimisation and inverse problems, stochastic differential equations.
5. After v1.0: MPI and several GPUs; Navier–Stokes, elasticity, Stokes
   and Helmholtz; integral and fractional equations; the Boltzmann
   collision operator; Vlasov–Maxwell; kinetic–fluid coupling;
   AI-enhanced numerics. Not planned: differential-algebraic systems.
6. Own implementations first. LAPACK, FFTW, HDF5, cuBLAS, cuSOLVER,
   cuSPARSE, cuFFT and OpenMP are optional providers wrapped in
   foundation; IMCE builds and passes its tests without them (CUDA
   configurations need the CUDA toolkit as now).
7. Device paths for the hot kernels only (BLAS, sparse, Krylov, operator
   application, explicit and IMEX time loops, phase-space transport).
8. Engine tier: two or three selectable strategies for every problem
   class; every other method stays at the library tier, can be named in
   a request and is assessed in the same way.
9. Applications: Python package, web platform over every capability,
   learned strategy predictor in production; the assistant as planned.
10. New work copies no reference code. The references are read for
    behaviour, published coefficients and test design. Files ported from
    asc-cpp before this date stay with their attribution.
11. Three parallel lanes.

## 2. Process repair (to do on this branch)

The repair must keep what makes the process trustworthy: evidence is
immutable and bound to the content it tested, a claim is verified by
tests and by a review from a different agent, and nothing is glued on
stale claims. Within that, it removes cost that buys no trust. Each item
needs tests in `tests/os` (or the build tests) that fail without it.

**P1. Re-gluing unchanged content does not reopen consumers.** Today a
result binds the manifest hash of each input node, and that hash covers
`glued_at` and `commit`. Bind instead a hash of what the input node
exports (its output content as the node hashes it, and its interface
files), so a re-glue with the same exports leaves every consumer sound.

**P2. CTX-OS exports only its binding rules.** A change to the tools,
`docs/PLAN.md`, `research/project.yaml`, the plan files, `tools/autodev.sh`,
the skill, `README.md` or `AGENTS.md` must not make any other node stale.
What other nodes depend on is the text of the binding rules of
`docs/OS.md` and `docs/CODING_STANDARD.md`. In the same way CTX-BUILD's
claims are narrowed to what each one is about, so that a change in `docs`,
`tools` or the CI files does not reopen it.

**P3. Scheduling metadata is not content.** `gate`, `days` and `title` of
a context are excluded from its content hash, claim specifications and
review subject. Moving a node to another gate reopens nothing.

**P4. Existing records stay valid.** Records made before this repair bind
manifest hashes. Give them a compatibility rule that is exact, not
permissive: an old binding counts when the input's exports at the bound
manifest equal its exports now (the glue manifests and their history in
git give the output hashes). After this branch merges, `tools/imce-os next`
must offer no re-verification of any node other than CTX-OS, CTX-BUILD
and nodes whose own tested content this branch changed. If a node other
than those is reopened, say why in the run log.

**P5. A gate that passed stays passed.** A whole-tree pass at a commit
latches its gate. `next` offers a whole-tree run only for the earliest
gate without a latched pass, and only when every member of its cover is
glued and sound, not after every merge. The last gate keeps its rule
(its run must be on the history it scanned). A later regression is found
by the next gate's whole-tree run and repaired through `gate-repair`.

**P6. The whole-tree digest covers tracked files only.** Untracked files
in a checkout must not change it. `/.agents/` is ignored.

**P7. Reviews judge content, not reruns.** Test results leave the review
subject. The tool checks mechanically that each result is on the current
content and claim specification. Recording the test round of an accepted
code review, or re-running a test on unchanged content, needs no new
review. The review prompt is generated by the tool from a template
(node brief, previous findings as a ledger with their state, diff since
the reviewed commit); incremental rounds run at medium effort.

**P8. Fast bookkeeping.** `tools/imce-os status --write` and `validate`
finish in under 60 seconds on this repository (cache content hashes per
run, avoid a git subprocess per path, use the C YAML loader when present).

**P9. No merge conflicts from bookkeeping.** The run log is one file per
node (or per branch), and `docs/STATUS.md` is regenerated on main after a
merge instead of being committed on node branches.

**P10. Fast tests.** One CPU configuration's full test run takes at most
15 minutes on the 16-core development machine, and the CI jobs finish
inside their time limits:

- clang-tidy runs per file in parallel with a cache keyed on the file,
  its included headers and the flags;
- tests that do not depend on compiler or build type (policy, mutation,
  architecture, document and OS tests) carry a label and run once per
  whole-tree run, not once per configuration;
- `ctest -j` is safe (nested builds use their own directories or a
  resource lock);
- presets are named by compiler, with CUDA presets and one binary
  directory per preset and compiler; the dependency cache is shared
  between worktrees; a compiler cache is used when present;
- Doxygen tests either run in CI or fail visibly when the tool is absent.

**P11. The loop.** `tools/autodev.sh` reads the last gate from
`research/project.yaml`, defaults to three lanes, gives each iteration a
time limit, takes a lock per lane and rotates its logs. The skill
describes the layer order and the rules above.

**P12. Stale files.** Remove allow rules for tools that do not exist,
keep the decision index equal to the records, and delete or archive any
file the tools no longer read.

## 3. Order of work

1. Reopen CTX-OS; implement P1 to P9, P11 and P12 with tests; verify,
   review and glue CTX-OS.
2. Reopen CTX-BUILD; implement P10 and the narrowed claims of P2; run the
   configurations; review and glue CTX-BUILD.
3. Show P4 on the merge candidate (`tools/imce-os next` and
   `tools/imce-os status`), integrate, and regenerate the status page.

If one item cannot be done without weakening section 2's first paragraph,
leave it out, record why in the run log, and integrate the rest.
