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
- No model provider or model is chosen. The choice is technical
  (ADR 0015); its spending, account and data terms need the lead's
  approval.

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
   real adapter. This record chooses no provider. A separate later
   record names the provider or local model, its licence and data terms
   and a cost cap; it is the only owner of that choice. S1.2 (ADR 0003)
   only lists the licence and data-terms questions for it. It blocks only the real adapter and the real
   demonstration; the protocol, the tools and the panel are accepted
   against the test double.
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
8. **Data boundary.** Send only fields on a per-tool allow-list that
   A1.1 fixes and Codex reviews: identifiers of models and methods,
   field names, units, validation messages and record summary fields.
   Parameter values, initial and boundary data and free text from the
   user are sensitive by default: they are sent only for a request the
   user has marked shareable, and otherwise replaced by their field name
   and type. Never send source code, full field data, file paths,
   environment data or keys. Keys come from the environment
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

- Decided under ADR 0015 in M0.1: Claude proposes it, and Codex's
  independent review verifies the data boundary of item 8 against the
  security constraints. The provider is not a condition of this record
  (item 2).
- M0.1 reviews the proposed interfaces, read-only tools, user control,
  data categories, offline fallback and the separation between a
  prediction and realised error assessment. A1.1 specifies and tests the
  detailed allow-list. The independently reviewed architecture takes
  effect through the authorised merge. A1 implementation and the PC1
  checks below follow that decision.

## Learned predictor evaluation and production

L1 pre-registers the metrics, grouped splits, calibrated rule baseline,
lead's production margin and fallback before training or access to held-out
data. Codex independently verifies the registration. L2 evaluates the
frozen model once on the frozen held-out groups and reports all outcomes,
including negative results, under the learning-experiment protocol.
Production use requires independent confirmation of the pre-registered
margin, no additional false successes, coverage and fallback checks, and
the lead's separate approval of the L3 release extension. Until then the
production selector uses the calibrated rule. L1 and L2 supply evidence
for learning research and production, after PC1 architecture approval.

## Consequences

- Units A1.1–A1.3 (PC1) are specified in M0.1 against this draft and
  approved at M0. They start in W12, and only after this record is
  accepted.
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
- Protocol tests run offline in CI with the test double. Outbound
  payloads contain only allow-listed fields, and sensitive values only
  for a request marked shareable.
- The real demonstration runs only after the provider record is
  accepted and is reported separately, with its record.
