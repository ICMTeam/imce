# 0005. Contracts

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-12 |
| Node | CTX-CONTRACTS |
| Supersedes | none |

## Context

Three documents cross every boundary of IMCE (PLAN section 3.2):

- the **problem specification**: the problem, its quantities of interest
  (QoIs) with a target accuracy each, the compute budget;
- the **method card**: what the catalog knows about one method, including
  the applicability predicate of each estimator (E1);
- the **run record**: what one request did and concluded, read back for
  replay and calibration export.

`foundation.records` represents and validates them in C++
(CTX-F-RECORDS), `engine.request`, `engine.catalog`, `engine.assess` and
`engine.record` consume them, and the CLI, the web application and the
assistant read them. PLAN section 3.2 asks for one version per increment
that adds only the fields a current consumer needs: v0 at M0 for the ODE
family, v0.2 at M2 for spatial problems, then the space–time and
phase-space increments. `docs/mathematics/error-and-cost.md` defers to
this record the field-level representation of the evidence classes and
outcomes, and whether a user cancellation becomes a separate outcome.

Constraints: `docs/OS.md` binding rule 8 (no dependency outside
`docs/dependencies.json`, which lists no Python schema library), R8–R12,
E1–E5, and the overlaps OVL-CONTRACTS-RECORDS (the C++ records implement
the contract version and its schema digest) and OVL-CONTRACTS-ASSESS
(`engine.assess` returns exactly the contract outcomes).

## Options

**Schema language**

- **JSON Schema 2020-12.** A published standard with validators in every
  language; the documents are JSON, which `foundation.io` already reads
  with nlohmann_json (ADR 0003). Cross-field rules (a failure names a
  reason; an inapplicable estimator gives no number) are expressible with
  `if`/`then`.
- **C++ structs as the definition.** One source for C++, but Python
  tooling, the web application and the assistant would have no
  machine-readable definition, and CTX-F-RECORDS could not be checked
  against an independent one.
- **Protocol Buffers or another IDL.** Adds a code generator and a
  dependency, and the stored records would no longer be readable JSON.

**Validator in Python**

- **The `jsonschema` package.** Complete, but it is not in
  `docs/dependencies.json` and adding it (with its four dependencies)
  reopens CTX-DEPS.
- **A standard-library validator for a declared subset.** Small; it
  refuses any keyword outside the subset, so a schema can never carry a
  constraint the validator silently ignores.

**Cancellation**

- **Keep `failed` with reason code `cancelled`** (the interim rule of
  error-and-cost.md section 2).
- **A seventh outcome `cancelled`.**

## Decision

### Contracts v0.1.0

The contracts are JSON documents defined by three JSON Schema 2020-12
files in `contracts/schemas/0.1.0/`: `problem_specification.schema.json`,
`method_card.schema.json` and `run_record.schema.json`, with `$id`
`urn:imce:contract:<contract>:<version>`. They hold the M1 fields of
family A and nothing else:

| Contract | Fields of 0.1.0 |
|---|---|
| Problem specification | `contract`, `version`, `id`, `mode` (`normal` or `benchmark`), `model` (the relaxation ODE $u'=-(u-\cos t)/\varepsilon-\sin t$: `epsilon`, `initial_value`, `interval`), `declared_scales`, `qois` (`endpoint` or `samples` with `times` and `interpolation`, metric `max_abs`, positive `tolerance`), `budget` (`wall_time_seconds`, `memory_bytes`, `devices`) |
| Method card | `contract`, `version`, `id`, `name`, `family` (`ode`), `models`, `scheme`, `order`, `stability` (unconditional, or conditional with `max_step_over_scale`), `step_control` (an embedded difference used for local step control only, E5), `work_per_step`, `estimators` (`global_step_doubling` with its evidence class, acting on the observation operator (E2), its applicability predicate (E1) and safety factor (E3)), `devices` |
| Run record | `contract`, `version`, `id`, the `problem` as received, `provenance` (engine version, commit), `selection` (work weights fixed in advance and their source, every candidate with its predicted work and, if filtered, its reason, the chosen one), `attempts` (at most two: one retry), `results` per QoI, `assessment` (outcome, reason code, per-QoI tolerance, evidence class, estimator, applicability, estimate, met), `cost` (raw work, weighted work, measured wall time, peak memory and phase times) |

The outcomes and the evidence classes are the run-record definitions
`$defs/outcome` and `$defs/evidence_class`, spelled exactly as in
error-and-cost.md sections 2 and 1: `target_met`, `target_missed`,
`budget_exceeded`, `infeasible`, `assessment_unavailable`, `failed`, and
`Prediction`, `Indicator`, `Posterior estimate`, `Certified bound`,
`Reference error`. The method card refers to the same definition.

The schemas enforce only what each listed entry of a single document
shows, structurally:

- `met: true` only with a posterior estimate, a certified bound or a
  reference error (R8), and no reference error in a `normal` request (R9);
- no estimate and `met: null` when the estimator is not applicable (E1);
- `target_met` only if every listed QoI assessment is met,
  `target_missed` only if a listed one is not, `assessment_unavailable`
  only if a listed one could not be assessed;
- `target_met` and `target_missed` only with a completed attempt and at
  least one result; `infeasible` only with nothing chosen and nothing run;
- `reason_code` exactly when the outcome is `failed`; a cancelled attempt
  only with `failed`/`cancelled`, and `failed`/`cancelled` only with a
  cancelled attempt or none; an attempt stopped by the budget only with
  `budget_exceeded`;
- a filtered candidate states its reason.

They do not establish that the record is complete or true. Rules that
relate entries to each other or need arithmetic are **semantic
validation**, which belongs to `engine.request`, `engine.catalog` and
`engine.assess`:

- QoI coverage depends on the outcome. For `target_met` and
  `target_missed` every requested QoI has exactly one result and one
  assessment. For `assessment_unavailable`, which follows a completed
  solve, every requested
  QoI has one assessment and one result. For `budget_exceeded` and
  `failed` (cancellation included) results and assessments exist only for
  the QoIs computed or assessed before the run stopped, possibly none. For
  `infeasible` there are none. In every case no QoI appears twice and no
  entry names a QoI that was not requested.
- A result of an `endpoint` QoI is a number, one of a `samples` QoI has
  one value per observation time.
- QoI ids and candidate ids are unique; the interval is ordered and the
  observation times lie in it; the chosen candidate and each attempt's candidate are among
  the candidates; a cancelled attempt is the last one; the weighted work
  equals the weights times the counts.
- Without an attempt nothing was computed: a record with no attempt has no
  result and no QoI assessment.
Whether the evidence really came from the realised solve (R8) is shown
by the engine's tests, not by a schema.

`contracts/validator.py` is the reference validator: standard library
only, the subset of JSON Schema 2020-12 the schemas use (`$ref`, `type`,
`enum`, `const`, `properties`, `required`, `additionalProperties`,
`items`, `minItems`, `maxItems`, `uniqueItems`, `contains`, `minimum`,
`maximum`, `exclusiveMinimum`, `minLength`, `pattern`, `allOf`, `anyOf`,
`oneOf`, `not`, `if`/`then`/`else` and the annotations), refusing any
other keyword and any other dialect. Its profile, which every reader of
the contracts must follow, is:

- **Numbers are exact, within a stated range.** JSON Schema compares
  numbers by mathematical value, so a reader must not round before
  validating: `1.00000000000000001` is not an integer and `1e-400` is
  positive. A number token has at most 100 characters and a decimal
  exponent of at most 9999 in magnitude; a document with any other number
  is refused as unreadable, never approximated. The Python reader keeps
  every number with a fraction or exponent as a decimal. A C++ reader must
  decide from the number's text where a `double` would change the
  decision.
- **Patterns are portable.** `pattern` has the ECMA-262 meaning JSON
  Schema prescribes, with the `u` flag: matching is by code point, so a
  character outside the Basic Multilingual Plane is one character, as in
  `minLength`. A schema may use only the following grammar, which has that
  meaning in the reference validator too; the validator refuses anything
  else. Literals other than the syntax characters
  `\ ^ $ . | ? * + ( ) [ ] { }`, which are written escaped (`\/` too);
  `\d \w \D \W` (ASCII); groups `( )` without `(?`, nested at most 32
  deep; alternation; one quantifier `* + ? {n} {n,} {n,m}` after an atom,
  never after another quantifier or an anchor, with bounds written in
  decimal without leading zeros, at most 1000, and n ≤ m; anchors `^` and
  `$` (end of the input: a trailing newline does not match); classes
  `[...]` and `[^...]` of literals, escapes and ranges `a-z` (low ≤ high),
  with `[ ] ^ -` written escaped. A pattern has at most 1000 characters.
  Not in the grammar: `.`, `\s`, lookaround, flags, lazy and possessive
  quantifiers, backreferences, empty classes.
- **One resource per file.** `$id` and `$schema` appear only at a
  schema's root. `$ref` names a registered `$id` and optionally a
  fragment that is a well-formed percent-encoded JSON Pointer (RFC 3986,
  RFC 6901) to a place that holds a schema (the root, a subschema of an
  applicator, an entry of `properties` or `$defs`), never into literal
  data such as a `const` value. Every reference of every registered
  schema is resolved before any validation, whether or not it is used.
- **Strict JSON.** Duplicate keys and `NaN`/`Infinity` are refused.

The fixtures in `contracts/fixtures/0.1.0/` are the shared conformance
set: every file under `valid/` is valid, every file under `invalid/` is
invalid, and `invalid/expectations.json` names for each the valid fixture
it was made from, the edit made to it (a JSON Patch, RFC 6902, restricted
to `add`, `remove` and `replace` with no other members and never on the
whole document), the JSON
Pointer and keyword of the error the fixture's 0.1.0 schema reports, the
rule it breaks and, where choosing the schema by `contract` and `version`
already refuses the document, the error that dispatch reports
(`dispatch`).
CTX-F-RECORDS must agree with this set (its A1).

### Versioning

1. The three contracts share one version, written `MAJOR.MINOR.PATCH`.
   v0 of PLAN section 3.2 is **0.1.0** (M0, ODE). Later increments,
   including PLAN's v0.2 for M2, are numbered by item 3.
2. Every document carries `contract` and `version`. A reader chooses the
   schema by these two fields and refuses a contract or version it does
   not implement; there is no default version.
3. A version's schemas live in `contracts/schemas/<version>/` and are
   never edited once integrated. Any change, even to a description, is a
   new version. The bump is decided on **payloads**: a document without
   its `version` field and without the `version` field of every contract
   document embedded in it (the `problem` of a run record). The three
   contracts move together, so an embedded document always has its
   container's version, and a migration rewrites every one of these
   fields.
   - Before 1.0.0: (a) a planned increment of PLAN section 3.2
     (spatial, space–time, phase-space) is **MINOR**, even when it is
     additive; (b) otherwise a change in which every valid payload of the
     old version is a valid payload of the new one with the same meaning
     is **PATCH**;
     (c) every other change is **MINOR**. The first rule that applies
     decides. PATCH covers a description, a new optional field or a
     widened enumeration, and its migration only rewrites the `version`
     fields; MINOR covers, among others, a new required field or a
     removed, renamed or narrowed field, and its migration preserves
     meaning.
   - From 1.0.0: PATCH only when the set of valid payloads is unchanged,
     MINOR when it only grows (additive), MAJOR otherwise.
   - Example: an M1 consumer that needs one more optional field of 0.1.0
     gets 0.1.1; a required one gets the next free MINOR. The spatial
     increment of M2 is a MINOR even if it only adds, 0.2.0 unless an
     earlier change took that number.
4. The **schema digest** of a version is the SHA-256 of the sorted lines
   `<repository path>\0<SHA-256 of the file>\n`, one per file of
   `contracts/schemas/<version>/` (no executable bit), which equals the
   directory hash of `tools/imce-os`. For 0.1.0 it is
   `70031ae0e8004d6bbbae041a7ade3bca87af6ab7504d4058188a41bb9f1aa37f`.
   `research/interfaces/contracts.json` states the version and this digest;
   `research/interfaces/records.json` states the versions C++ implements
   and their digests, and OVL-CONTRACTS-RECORDS compares them.

### Compatibility

1. Every object is closed (`additionalProperties: false`). A field is
   added only with a new version, so a reader never silently ignores a
   field it does not understand, and a document never carries a field of
   a later increment (M2+ fields are not in 0.1.0).
2. Readers are backward compatible: a reader accepts every version it
   lists (in C++, `contract_versions` of `records.json`), reading older
   ones through the migrations below. Writers write only the newest
   version they implement.
3. Forward compatibility is not offered: a 0.1.0 reader refuses 0.2.0.
4. The outcome and evidence-class vocabularies change only together with
   error-and-cost.md and `engine.assess` (OVL-CONTRACTS-ASSESS).

### Migration

1. Each new version `N` comes with a migration from its predecessor: a
   pure, total function from every valid document of the previous version
   to a valid document of `N` with the same meaning, kept in
   `contracts/migrations/` with its tests, which migrate every valid
   fixture of the previous version and validate the result against `N`.
   0.1.0 is the first version and has none.
2. A migration that cannot preserve meaning (a field whose meaning
   changes) is refused: the change gets a new field name.
3. Stored run records are never rewritten. They keep their version and
   their bytes; replay and export read them through the migrations in
   memory, so a record still replays the strategy, steps and verdict it
   recorded.
4. The fixtures of every version stay, so readers keep being tested
   against old documents.

### Cancellation

A user cancellation stays outcome `failed` with `reason_code`
`cancelled`: there is no seventh outcome. The six outcomes classify what
the assessment concluded about the target and the budget; a cancellation
is a fact about the request, not an assessment, and is fully stated by
the reason code and the attempts. A cancellation during an attempt stops
it at a safe point; that attempt has status `cancelled` and is the last.
A cancellation before the first attempt leaves `attempts` empty. Either
way the record is written with every cost spent (R10), and an attempt
with status `cancelled` appears only in a `failed`/`cancelled` record.
Keeping six outcomes also keeps OVL-CONTRACTS-ASSESS and the six-outcome
table tests of CTX-E-ASSESS unchanged. `reason_code` is present exactly
when the outcome is `failed`; its values in 0.1.0 are `cancelled`,
`invalid_request`, `solver_failure` and `internal_error`.

## Consequences

- CTX-F-RECORDS implements 0.1.0 in C++, lists it in
  `contract_versions` with the digest above, and passes every fixture.
  CTX-S-ODE writes its method cards against `method_card.schema.json`.
- CTX-E-ASSESS returns exactly the six outcomes; CTX-E-RUN records a
  cancellation as `failed`/`cancelled`.
- A consumer at M1 that needs a field 0.1.0 lacks adds it in a new version
  numbered by Versioning item 3 (0.1.1 for an optional field), with its
  schemas, fixtures and migration, an amendment of this record, and new
  results of CTX-F-RECORDS.
- The rows of `docs/decisions/README.md` are owned by CTX-OS and are left
  as they are; this record answers the "0005 Contracts" row.
- error-and-cost.md section 2 says cancellation is `failed`/`cancelled`
  "until ADR 0005 decides"; this record decides to keep it.

## Verification

`python3 -m unittest discover -s contracts/tests -v`:

- `test_validator.py` checks the validator against the JSON Schema 2020-12
  rules for each supported keyword, annotations included (cases taken
  from the specification), exact numbers (17-digit fractions, `1e-400`,
  `1e400`) and the numeric range, the ECMA-262 meaning of the pattern
  grammar and its limits, JSON Pointer fragments, and that it refuses
  unsupported keywords, patterns outside the grammar, references into
  literal data or that do not resolve (used or not), malformed fragments,
  embedded resources and other dialects, and reads strict JSON.
- `test_contracts.py` checks that every valid fixture validates and every
  invalid one is exactly its base fixture with its stated edit applied
  (applied strictly: RFC 6902 errors and operations outside the subset
  are refused) and is rejected with the expected
  pointer and keyword by its 0.1.0 schema and by dispatch; that the
  fixture
  inventory is the one listed in the claims; that the valid set covers
  family A (ε = 1, 0.1, 0.01, 0.001, endpoint-only and joint requests on
  the observation set of benchmarks.md section A, computed in exact
  arithmetic, the three M1 methods, all six outcomes) and that its run
  records also meet the semantic rules above as far as a record can show
  them (whether a listed result was really computed before a stop needs
  the engine's run and is not checked here); that the outcome
  and evidence-class enumerations equal the lists parsed from
  error-and-cost.md, verbatim and in order; that cancellation is
  `failed`/`cancelled` in both directions and the outcome prerequisites
  hold, including cases the fixtures do not isolate; that unknown
  versions, unknown
  contracts and later fields are refused, by dispatch and by the 0.1.0
  schemas themselves; that a record missing a requested QoI's assessment
  passes the schema (the documented boundary of structural validation);
  that this record states the decisions it is cited for; and that
  `research/interfaces/contracts.json` names the version, the schemas and
  the digest recomputed from the files.

The tests show that the files follow the record; whether the decisions
are sound is judged by the independent review.
