# 0015. Delegated technical decisions and trusted execution

| | |
|---|---|
| Status | Proposed |
| Effective | Not effective. Requires a separate lead-authorised adoption request, independent ACCEPT and lead merge under ADR 0010 |
| Date | 2026-12-07 |
| Unit | S0.2 |
| Supersedes if adopted | In part: ADR 0008 (the lead's reading of each unit file; lead-only acceptance of records), ADR 0010 (the lead's review of a specification's content in a planning PR), ADR 0011 item 4 ("lead approval" of listed extensions); the rule in `docs/decisions/README.md` that only the lead sets `Accepted` |

PR #4 proposes Part A and documents the ADR 0010 execution routes in
Part B. The [S0.2 scope amendment](../tasks/S0.2.md) proposes retaining
the launcher solely as a test fixture pending T10/T11.

**Adoption order.** First conclude PR #4 under ADR 0010, with this ADR
still Proposed. Then, if the lead designates a separate adoption PR,
request `Accepted on merge` in the Status row and the decision index,
and update the Effective row to name Part A and the trusted execution
rules in Part B. Cite the lead's planning and publication authority.
Obtain an independent ACCEPT on the published base and head, passing
required CI and the lead's merge. Only then may a producer satisfy its
`0015` prerequisite on fetched trusted main. Launcher activation needs
its own change, the live tests below, independent review and separate
security authorisation.

## A. Delegated technical decisions

**Problem.** PLAN 0 and 9, the instruction files and ADRs 0008, 0010 and
0011 send every technical choice to the lead: unit specifications,
acceptance criteria, decision records, environments, schedules. The lead
is the bottleneck (PLAN risk 7), and on 7 December 2026 eight of the
twelve open lead decisions (roadmap section 7) were technical.

**Alternatives.** (1) Keep the lead as technical approver. (2) Delegate
technical decisions to Claude and Codex, with independent review and
evidence, and keep strategy, resources and actual permissions with the
lead. (3) Delegate merging as well (ADR 0008 option C).

**Evidence.** The lead's directive of 7 December 2026 ("Delegated AI
technical decision-making"), which chooses (2) and excludes bypassing
permission controls. Option (3) stays rejected: merging is an actual
GitHub permission of the lead (PLAN 9.4).

**Decision.**

1. *Ownership.*

   | Owner | Decides |
   |---|---|
   | Claude proposes, Codex verifies | Mathematical algorithms, numerical methods and error estimation, software architecture and module boundaries within the four layers and 27 modules, third-party libraries, CPU/CUDA execution, web architecture and visualisation, AI models and algorithms, data contracts, benchmark design, tests and acceptance criteria, technical ADRs, unit specifications, dependencies, priorities and schedule, implementation, debugging and optimisation |
   | Lead | Strategy and product objectives; the release scope (PLAN 3), its cuts and new extensions; gate dates; resources and spending; external commitments (licences, contributors' agreements, publication); accounts, credentials, repository settings and security authorisations; runs on the GPU device; merge and tag; starting autonomous runs and allowing unattended ones |

   PLAN section 2 decisions 2 (language), 5 (references) and the CUDA
   choice in 6 are technical and change under item 2. The other
   section 2 decisions are the lead's.
2. *Procedure for a material technical decision.* Claude proposes it in a
   decision record, or in the specification that owns it, with: problem,
   alternatives, evidence, decision, rationale, independent review, risks
   and verification status. Codex reviews it independently in a saved
   report bound to the base and head. A draft is `Proposed`. Once the
   producer has the required evidence it may request adoption by writing
   `Accepted on merge` in the ADR and its index. This conditional text
   is a proposal for the final diff. Independent review is the other
   assistant's saved ACCEPT on that diff. Approval for publication is
   recorded outside the candidate under the existing lead mandate and
   permission controls. Only the lead's subsequent merge makes the
   decision effective. A changed head needs renewed coverage. There is
   no post-review edit to stamp the review into its own commit.

   Admission reads the ADR blob from the fetched trusted main commit.
   Both historical `Accepted` and `Accepted on merge` are effective
   there. A merged `Proposed` stays open. For this ADR itself the existing ADR 0010 procedure applies. Only a
   separate lead-authorised adoption request can activate it.
3. *Disagreement.* Claude and Codex settle a disagreement by a
   mathematical proof, an independent experiment, a minimal prototype or
   an explicit acceptance criterion, and do not repeat an argument
   without new evidence. If evidence is incomplete, they run a minimal
   experiment within Part B, choose a conservative, reversible option, or
   defer the affected unit and advance independent work.
4. *Minor implementation choices* need no record.
5. *Units.* Claude writes and schedules unit specifications in a planning
   pull request; Codex reviews their scope, paths, dependencies and the
   independence of their oracles; the lead merges. A specification is
   still merged before implementation, and the trusted base of ADR 0010
   still defines it. A unit's `Lead inputs` holds only items the lead
   owns under item 1. A `hold` is lifted by the owner of its reason.
6. *Gates.* Claude writes the gate report and decision proposal from the
   evidence; Codex verifies it; the decision is recorded in PLAN 11 with
   the merge. Moving a gate date or changing the release scope is the
   lead's.
7. *Human operations.* Where an actual permission is needed (merge, tag,
   a refused commit or push, a repository setting, a credential, a device
   run, spending), Claude gives the decided plan and the shortest
   command, and does not ask the lead to judge the technique again. No
   assistant bypasses a permission control or invents an approval, an
   observation or a test result.
8. *Workspaces.* The fixed reusable workspaces of AGENT_GUIDE section 13
   are adopted: one development workspace separate from the lead's
   checkout, units separated by branch. ADR 0010's isolated worktrees are
   read as that separation together with Part B; no folder per unit.

**Rationale.** It removes the lead from routine technical decisions and
keeps the controls that catch wrong decisions: written evidence,
independent review bound to exact revisions, CI, the lead's merge and
the actual permissions.

**Independent review.** Part A records the proposed operating rules. Claude independently reviews
Codex's substantive corrections on PR #4, including their interaction
with the earlier implementation. Formal review binds the published diff.

**Risks and verification status.** Two assistants can share a blind spot;
the safeguards are independent oracles (PLAN 10) and the evidence rules
E1–E5. Inspect PLAN 0 and 9, `CLAUDE.md`, `AGENTS.md`,
AGENT_GUIDE sections 2, 3, 5, 7, 9 and 12, `docs/decisions/README.md` and
the active unit files for these owners.

## B. Trusted execution and bootstrap

**Problem.** The GPU host holds the lead's data and credentials. A
launcher, dispatcher or Python checker from a candidate tree already
runs with host privileges before it can establish isolation.

**Alternatives and decision proposal.** Use the approved GitHub-hosted CI
route of ADR 0010, or a separately authorised disposable worker. A local
bubblewrap installation shares the GPU host's kernel. Its availability
does not authorise a host launcher. No approved launcher exists on the
current baseline. Keep the candidate launcher and its tests off that
host, including for self-tests. If the required toolchain or independent
worker is unavailable, record the test as unverified.

1. On the host use installed system Git for static inspection. For a
   host-side helper the entire executable chain, configuration, policy
   and scope specification must come from a separately pinned, reviewed,
   approved baseline. Check the actual base..head paths against that
   specification or the lead's planning mandate. A dispatcher from a
   clean base that imports a candidate helper is unsafe. Until this
   path is established, inspect the Git data manually and use trusted
   hosted CI for execution. Never use a candidate workflow, environment
   flag, successful sandbox self-test or PR label as host authorisation.
2. Test the new launcher *inside* an independently isolated disposable
   worker, supervised by controls outside the candidate. Give the worker
   only approved source and a screened toolchain, with no secrets, GPU,
   host home, host config, credential sockets, privileged services or
   workspace mounts. The outer supervisor admits inputs under the actual
   read-deny policy, closes inherited descriptors, and records the worker
   identity, toolchain, full SHA, command, output and exit status. Check
   bootstrap and negative cases independently before considering a
   reviewed, pinned installation. Enabling a GPU-host launcher would
   still require separate lead security authorisation.
3. For an evidence run the supervisor selects the exact commit. The
   prototype accepts `--commit FULL_SHA -- COMMAND`, reads ordinary
   blobs of that commit, refuses protected names, symlinks and submodules,
   and exports neither history nor working-tree files. It supplies a
   private writable copy, isolated network and devices, a fresh
   environment and the worker's read-only toolchain. Development tests
   on an authorised dirty snapshot are labelled development, with a
   digest of the actual input and a separate log. They cannot establish
   acceptance at HEAD. The commit-only launcher has no dirty overlay.
4. The worker operator may provision an approved, immutable bare source
   repository as a direct child of `/opt/imce/approved-deps/`, outside
   candidate control, with its approved pin at HEAD. With
   `--with APPROVED_DIR DEP_SHA` the launcher checks the canonical path
   and pin, exports only screened regular blobs and mounts that export
   read-only at `/with`. No approved dependency store means no extra
   mount. The operator must clear the *contents* and enforce all active
   protected paths for both inputs before provisioning them. A read-only
   mount by itself discloses every readable byte.
5. The lead retains the manual device run on a reviewed and explicitly
   authorised SHA under PLAN 9.4. No PR can schedule that machine.

**Independent review and verification.** The revised design and its
implementation await Claude's independent review. There is no acceptance
result for the new boundary. T10 and T11 need an independent worker with
the specified toolchain and fixtures. A passing policy job alone does
not establish those runtime properties.

## Consequences

- PLAN 0, 4.3, 8, 9 and 11, `CLAUDE.md`, `AGENTS.md`, AGENT_GUIDE,
  GETTING_STARTED, COMMANDS, the decision index, the roadmap's decision
  table, the unit files' `Lead inputs`, the prompts in `tools/task.sh`
  and the revised skills describe the proposed workflow. The existing
  unit-implement and unit-status skills reference relative dispatcher
  paths. On the GPU host those entry points stay unavailable while they
  would select candidate code (AGENT_GUIDE §5). Their own guards belong
  to the scoped workflow follow-up.
- S0.3 takes its method and location from its unit file. Its worker
  authorisation hold remains until the lead identifies the execution path. S4.2's replacement T9′ takes effect on authorised adoption. Only the
  lead can accept the run and authorise unattended operation.
- ADRs 0012, 0013 and 0014 are decided under Part A from their evidence:
  0012 after S0.3, 0013 and 0014 with the P1 product units in M0.1.

## Verification

S0.2 T10–T15 give the external worker, revision, admission, merge and
Record checks. Report each result against its actual inputs.
