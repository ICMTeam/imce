SUBJECT: c7ff893d092617b9a4167de5b46c2f0f2c0192c932623ee7a48f665d6f63ea59

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**REVIEW-12 finding 1 remains partially open.** `deps_log()` reads every path but returns only the latest dependency list for each output. `Graph` therefore misses an alias used only in a superseded record. In a read-only variant of the foundation log, an earlier record named the umbrella header as `imce_umbrella/foundation/imce/foundation.h` and the latest record named it by absolute path. Both spellings remained in `.ninja_deps`, yet the full judge passed. Compare every path record when checking aliases, keep the latest dependency list for traversal, and add this case as a regression. [judge_consumer.py:389](<repo>/tests/architecture/judge_consumer.py:389) · [judge_consumer.py:509](<repo>/tests/architecture/judge_consumer.py:509)

Findings 2 and 3 are fixed. The secondary-output case exposed the primary output’s logged header, and every damage fixture named `.ninja_deps`. All four existing release consumers passed, and all four mutants produced their expected refusals. I ran 25 parser cases directly and three log cases in memory. The full 56-case run remains pending.

VERDICT: return
