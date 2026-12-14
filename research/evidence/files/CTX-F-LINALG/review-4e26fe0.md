SUBJECT: 9a912fb0c1bacb520b47361a91989542239c00df6b15b3b85c50f1cd77b2beb3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking — stale review citations.** `research/claims/CLM-LINALG-SPACES.yaml:31` and `research/claims/CLM-LINALG-CHECKS.yaml:47` cite `EVD-LINALG-REVIEW-4`, whose prerequisite manifest (`research/evidence/EVD-LINALG-REVIEW-4.yaml:24`) predates the re-gluing of CTX-F-ARRAY. The brief explicitly reports both citations as glue blockers. Remove both citations, preserve the historical review record, and cite a fresh accepting review on all three claims.

**Non-blocking.** Rule 8 is satisfied. The code, notices and context match the requested baselines. All seven re-verified nodes are sound. All six current non-review records match their source hashes, claim specifications, tested inputs and prerequisite manifest. The logs confirm all four CPU suites (245/245), the requested refusal and quality checks, both CUDA suites (41/41) including both registrations and host/device comparisons, and successful offline NumPy regeneration. I ran no configuration, build or tests.

VERDICT: return
