# Learned strategy prediction: experiment protocol (draft)

Status: draft for pre-registration at L1 (P2). The lead fixes the
production threshold (decision D10) before any training. The result is
reported honestly and may be negative.

## Question

Under the same candidate set, hard constraints and budget accounting,
can a learned error (or work) predictor lower selection cost relative to
a calibrated rule baseline without increasing false successes?

## Design

| Item | Plan |
|---|---|
| Targets | Error prediction for families A and B (cheap data, many samples); family C data test extrapolation |
| Features | Declared scales, method and order, discretisation parameters (such as Δt/ε, h/ε), QoI type. No reference solution |
| Labels | Errors measured independently in benchmark campaigns (offline only) |
| Rule baseline | Asymptotic formula from the method order, constants fitted on the calibration set |
| Candidate models | Simple, interpretable models: regularised regression on log features, gradient-boosted trees. A neural network only if the data call for it |
| Split | By physical problem group, parameter family and scale path into training/calibration, validation and a frozen held-out set. Refinements, retries and derived samples of one problem never cross sets. The held-out set is evaluated once |
| Samples | Failed, rejected and prediction-unavailable records are kept, not only successes |
| Metrics (pre-registered) | False success and false failure counts, target satisfaction rate, gap to the lowest measured feasible work, prediction-interval coverage, share of unavailable predictions and fallbacks, inference overhead |
| Production threshold | No more false successes, and a selection-cost improvement of at least the margin the lead sets in advance; fall back to the rule outside the training coverage or when the prediction is invalid |
| Serving | Exported as JSON (coefficients or trees), evaluated by a small self-contained evaluator in `engine/select`. No inference runtime in v1.0 |
| Reproducibility | Frozen weights, feature definitions, training configuration and data digests; the run record names the predictor and any fallback reason |

## Steps

| Step | Window | Content |
|---|---|---|
| L1 | P2 | Pre-registration, data export, grouping, rule-baseline evaluation |
| L2 | P3 | Training and validation, one held-out evaluation, independent report (may conclude "no better than the rule") |
| L3 (extension) | P4 | Only if L2 meets the threshold: wire into `select` and extend to the released kinetic tasks |

No online learning, no automatic replacement of the production policy,
no model that changes numerical code. Predictions never override
stability, model applicability or resource constraints. The posterior
assessment still decides the outcome.
