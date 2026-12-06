# Applications

Applications are outside the four core targets. They use only the
public `Solve` entry, the CLI and the job directory. This page states
their boundaries. [ADR 0013](../decisions/0013-web-application.md) and
[ADR 0014](../decisions/0014-ai-architecture.md) (both Proposed) hold the
decisions; units W and A are specified in M0.1 against them, approved at
M0, and start in W12 once the decisions are accepted. There is no
application module index and no directory for future AI algorithms.

## 1. Placement

```text
apps/
  cli/            command-line entry (release baseline)
  web/
    service/      local application service (Python standard library at PC1)
    ui/           static pages (plain JavaScript, Canvas/SVG, no build tool)
python/           offline research and training tools
```

These directories are created by the first approved unit that needs
them.

## 2. Responsibilities

| Component | Responsibility | Boundary |
|---|---|---|
| CLI | Validate, solve, replay; `--job-dir` writes events and the record | Thin adapter of `Solve` |
| Application service | Forward validated requests, job lifecycle, isolated execution, subscription, cancellation, result reading | Runs the CLI as a subprocess; repeats no mathematics |
| Event adapter | Writes engine events to the job's event stream; throttles and downsamples | Protocols such as HTTP never enter the core |
| Web UI | Problem editor, scale/accuracy/budget settings, live curves and fields, strategy and error/cost evidence, replay | Interpolates and downsamples for display only |
| AI assistant | Drafts specifications, explains records | Read-only tools; never submits (ADR 0014) |
| Training tools | Data export, training, held-out evaluation | Offline in `python/`; ship JSON models only |

The web platform is local: a browser and a local computing service. No
large visualisation platform, CAD, 3D scene editing, remote scheduling
or multi-tenant service in v1.0.

## 3. Rules

- **Same entry, same numbers.** Web and CLI run the same executable on
  the same validated specification.
- **The record is authoritative.** Previews are marked as previews. The
  service's job state is separate from the numerical outcome.
- **Live means progressive.** No hard real-time or per-step frame
  promise. Simulation time, wall time and browser frame rate are shown
  separately. A steady elliptic solve shows solve, refinement or
  candidate progress and never invents a physical time.
- **Short jobs are shown as they are.** A scalar ODE may finish before
  the first refresh. Streaming is tested with a job long enough for it.
- **GPU paths** copy downsampled data at a bounded rate. Transfer bytes
  count as cost. No full synchronous copy per step for plotting.
- **Preview budget.** A capped fraction of the request budget, frozen by
  the lead after calibration. Beyond it frames are dropped. Preview on or
  off and its reserve are fixed at submission and recorded; subscribers,
  reconnects and drawing rate change only the frames delivered, never
  the solve (R11, ADR 0013).
- **Cancellation** happens at safe points between steps and leaves a
  record with reason `cancelled`.
- **Security.** 127.0.0.1 by default; validated data only; no paths,
  shell or code; the service and assistant hold no merge, GPU or deploy
  credentials.

The limits of these rules (bounded, not non-blocking, file appends; a
measured, not assumed, observer cost; strategy identity only when the
budget does not bind) are stated in ADR 0013.

## 4. Assistant

Flow: question → approved model notes and method cards → structured
draft with assumptions and missing items → deterministic validation →
user reviews and submits in the form → service → engine → events and
record → explanation grounded in record fields.

- Tools at PC1 are read-only: `list_models`, `get_model_doc`,
  `list_methods`, `get_method_card`, `validate_spec`, `propose_spec`,
  `get_job_status`, `get_record`.
- The page renders numbers from the run record; the assistant cites
  fields and states the evidence class, or says "unknown".
- Knowledge comes from approved method cards, model notes, mathematics
  documents and real run records through simple catalogue queries. No
  knowledge graph or vector database.
- The assistant's log is an application record (`assistant.jsonl`), not
  part of the run record.

## 5. Learning

The learned strategy predictor is an engine function, not an
application. Its protocol is
[learning-experiment.md](../mathematics/learning-experiment.md).
Operator learning, learned surrogates, learned reduction and learned
preconditioning are extensions; they enter as ordinary method-card
candidates with their own error evidence.

## 6. Checkpoints

| Checkpoint | Capability | Minimum acceptance |
|---|---|---|
| PC1 | ODE closed loop: configure model, scales, tolerance and budget; start; live state and u(t); candidates, selection and error estimate; final record and replay. Assistant prototype | CLI and web give the same strategy, steps and verdict; observer on/off gives identical numbers; long job streams; slow client and reconnect do not affect the solve, also under a binding budget with a controlled clock; cancel leaves a valid record. Assistant tests of ADR 0014 |
| PC2 | Fine coefficient, solution, gradient and flux; fine/coarse comparison; evidence that different QoIs select different strategies | Preview downsampling does not change the accuracy assessment |
| PC3 | Live u(t, x), time axis and playback, space–time heat map, mesh and step information; binary field frames | Streaming overhead measured and charged |
| PC4 | f+, f−, ρ and targets; scale and scheme comparison; GPU preview path | CPU and GPU previews agree; transfer and rendering overhead measured |
| PC5 | Reproducible demonstration, user documentation, export and replay | End-to-end acceptance; without the web, CLI and libraries still work |

Performance acceptance compares preview off and on, normal and slow
clients, and CPU and declared GPU paths: total time, extra peak memory,
transfer bytes, snapshot latency and browser frame rate. Limits are
frozen after calibration on the designated host. No frame-rate or
speed-up promise is made in advance.
