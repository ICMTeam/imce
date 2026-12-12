SUBJECT: 4cb5d7f964c0f45dd56217cd9b389591996f0175671d0f371851b86aea51be7d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

1. **Blocking — A3 lacks current evidence.** `research/claims/CLM-OS-CI.yaml:12` cites `EVD-OS-CI-8`. The workflow still matches the claim, but changing binding rule 8 changed the claim specification pinned by that record. The brief explicitly reports A3 stale. Repeat the CI verification against the current specification, record and cite the new result, then rebuild the review subject.

2. **Blocking — CTX-F-CORE receives conflicting copy instructions.** `research/contexts/CTX-F-CORE.yaml:21` imports the coding standard, which requires an entry in root `NOTICE` at `docs/CODING_STANDARD.md:74`. Rule 8 directs the same node to `notices/<CTX>.txt`. Update the coding standard to point to rule 8 and correct the same outdated paraphrase at `docs/decisions/0003-third-party-libraries.md:29`. The five CTX-OS instruction sources named in the request are consistent.

**Non-blocking.** Validation exited 0. Both new result files match their recorded SHA-256 hashes, and the saved suite output reports 222 tests passed. I did not rerun the suite. A1 and A2 await sealing after review. The one-time root `NOTICE` edit also requires CTX-BUILD re-verification before CTX-F-CORE can rely on it.

VERDICT: return
