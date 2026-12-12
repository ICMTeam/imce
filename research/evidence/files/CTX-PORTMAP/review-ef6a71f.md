SUBJECT: ccf8046aeddc3731037b09ea69ee818d00918d0b61e22e09cb26171d03a5fd26

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

A1 passes for all 27 baseline modules. Previous findings 1, 3 and 5 are fixed. Finding 2’s relocated-entry mutant now fails as intended, but the checker still accepts an incorrect source digest. Finding 4’s ganapol and documentation changes work, but the revised A3 claim adds a licence-content assertion the checker does not verify.

**Blocking findings**

1. **A2 accepts a lead record whose parsed digest differs from the source digest.** The checker stops reading `sources` at the first blank line. In memory, I inserted a blank line after the genuine digest and continued that YAML scalar with an indented `extra`. The YAML loader returned a different digest, yet `check_docs` reported zero failures. A second correctly hashed source after a blank line also passed the intended single-entry check. The committed lead record itself is correct. Pin the SHA-256 of the immutable record alongside its source digest, or compare the parsed `sources` value with the required one-entry sequence. Add a regression for the continued digest. [Checker:298](<repo>/research/evidence/files/CTX-PORTMAP/check_portmap-9.py:298) · [A2 claim:6](<repo>/research/claims/CLM-PORTMAP-MDECPP.yaml:6)

2. **A3 claims to verify the contents of Lebedev’s `COPYING.LESSER`, but the checker only tests path existence.** I supplied an empty blob at that path in memory. `check_docs` reported zero failures and never read its contents. The actual pinned blob contains the GNU LGPL version 3. Check its bytes against a fixed digest of the reviewed text, or narrow the automated claim to file existence and identify the content determination as reviewed. [Checker:399](<repo>/research/evidence/files/CTX-PORTMAP/check_portmap-9.py:399) · [A3 claim:23](<repo>/research/claims/CLM-PORTMAP-NOTICE.yaml:23)

**Closed findings.** For finding 1, section 3 and the recorded result now describe the literal prefix filter, including generated `#` lines. For finding 3, independent fixtures confirmed refusal of both an orphan sidecar and a `%PDF-` blob lacking `%%EOF`. For finding 4, a nested ganapol `COPYING` file was refused, and the checker identifies the reviewed provenance and publication determinations. For finding 5, the mutant removes the complete asc-cpp block and asserts that asc-cmake immediately follows the lead text.

**Verification.** My read-only rerun at `ef6a71f` reproduced every CHECK-9 JSON field except the expected commit ID, including all 69 mutant refusals and zero copy-scan hits across 262 files. Source and tested-input hashes matched for CHECK-9, REVIEW-8 and LEAD-1. `tools/imce-os validate` passed. The diff stayed within the node’s permitted paths and records. ADR 0001, layer boundaries and engine invariants were unaffected. The repository remained clean. I ran neither a build nor ctest.

VERDICT: return
