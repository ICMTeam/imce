# 0014. AI architecture

| | |
|---|---|
| Status | Proposed |
| Date | 2026-12-04 |
| Unit | S0.2 |
| Supersedes if accepted | none |

## Context

- The release baseline includes a constrained AI scientific assistant;
  an independent held-out evaluation of at least one learned strategy
  predictor is a required research delivery (`docs/PLAN.md` section 3).
- Mathematical admissibility and realised error assessment stay
  authoritative (PLAN rules R8, R12).
- No model provider or model is chosen. Choosing one has licence,
  privacy and cost consequences that belong to the lead.

## Decision (proposed)

1. **Three directions, three owners.**

   | Direction | Question | Owner | v1.0 level |
   |---|---|---|---|
   | AI for interaction | Help users state problems and read results | Assistant in the web application service | Release baseline |
   | AI for decision | Choose better among admissible strategies | Engine `select` (predictor) and `record` (data export) | Research delivery; production use is an extension |
   | AI for computation | Lower numerical cost with data | Candidates in kernels and solvers with method cards | Extension |

   AI is not a fifth layer. Hand-written rules are not a trained model.
2. **Provider-neutral interface.** One adapter interface with structured
   output and tool calls. The first version has a test double and one
   real adapter. The provider and model are chosen in an amendment to
   this record before unit A1.1 ends.
3. **Structured outputs.** The assistant produces a problem-specification
   draft that separates user-given values, assumptions, defaults and
   missing items. Missing items are never filled in by the assistant.
4. **Restricted read-only tools.** PC1 whitelist: `list_models`,
   `get_model_doc`, `list_methods`, `get_method_card`, `validate_spec`,
   `propose_spec`, `get_job_status`, `get_record`. None has side effects.
   Arguments are validated against a schema.
5. **User-controlled submission.** Submitting, cancelling and parameter
   sweeps are user actions in the page, never tools.
6. **Numbers come from records.** The assistant cites record fields; the
   page renders the numbers from the run record. The assistant states the
   evidence class (reference error in benchmarks only, estimate,
   certified bound, prediction, unknown).
7. **Bounded loop.** Limits on tool rounds, tokens, waiting time and
   cost. One retry on invalid output, then a clear error.
8. **Data boundary.** Send only the needed fields of specifications,
   method cards and records. Never send source code, full field data,
   file paths, environment data or keys. Keys come from the environment
   and are never logged. Retrieved text and free text in records are
   untrusted input and cannot raise privileges.
9. **Rule-based fallback.** With AI disabled or no network, the form,
   CLI and every computation work. The development assistants (Claude,
   Codex) are not runtime dependencies.
10. **Offline training and independent evaluation.** Training happens in
    `python/` tools only. Models are exported as JSON (coefficients or
    trees) and evaluated by a small self-contained evaluator in
    `engine/select`; v1.0 needs no inference runtime. The pre-registered
    protocol is `docs/mathematics/learning-experiment.md`. No online
    learning, no automatic replacement of the production rule.

## Conditions for acceptance

- The lead chooses the provider or local model, its licence and data
  terms, and a cost cap (open: listed in `docs/roadmap/README.md`).
- The lead sets the production threshold for a learned predictor
  (decision D10).

## Consequences

- Units A1.1–A1.3 (PC1) are specified at M1 against this record.
- `foundation.inference` stays an extension until a neural model
  consumer is approved.
- The run record gains predictor ID, version and fallback reason when a
  predictor is first used (M3 at the earliest).

## Verification (PC1)

- Scripted requests: complete (draft validates and matches), incomplete
  (missing items flagged, none invented), out of scope (refused with the
  supported models listed).
- Every number in an explanation comes from a record field.
- Provider down, invalid structure, a non-whitelisted tool and the round
  limit each give a clear error; computation is unaffected.
- With AI disabled, form and CLI are complete.
- Protocol tests run offline in CI with the test double.
