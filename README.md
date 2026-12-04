# IMCE

Given a mathematical problem, target accuracies and a compute budget,
the Intelligent Multiscale Computing Engine aims to select the cheapest
admissible strategy that meets those targets, execute it and report
the evidence for its accuracy and cost.

The proposed roadmap starts with time integration of a fast relaxation,
then spatial approximation of a heterogeneous material. A coupled
evolution problem tests their composition before the first kinetic
application. The repository currently contains planning and workflow
tools. The v1.0 target is 5 December 2027. [Proposed scope and rationale](docs/decisions/0011-multiscale-foundations.md)

## Start here

```bash
tools/task.sh status           # progress, what can start now, what waits and why
tools/task.sh ready            # inspect candidate units and their prerequisites
```

[docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) walks through all of it.

| Read this | For |
|---|---|
| [docs/PLAN.md](docs/PLAN.md) | The plan: goal, binding decisions, architecture, work packages, gates |
| [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) | How the lead runs the repository, step by step |
| [docs/tasks/README.md](docs/tasks/README.md) | The work units and their status |
| [docs/AGENT_GUIDE.md](docs/AGENT_GUIDE.md) | How a unit is specified, implemented, verified and recorded |
| [docs/CODING_STANDARD.md](docs/CODING_STANDARD.md), [docs/DOCUMENTATION_STANDARD.md](docs/DOCUMENTATION_STANDARD.md) | How code and documentation are written |
| [docs/README.md](docs/README.md) | The index of all documents |

## Layout

| Path | Content |
|---|---|
| `docs/` | The plan, the standards, the work units, decision and evidence records |
| `tools/` | The unit runner and the repository checks |
| `.claude/` | Claude Code settings and the unit skills |
| `.github/` | The policy workflow and the pull request template |
| `AGENTS.md`, `CLAUDE.md` | The instructions every assistant session starts from |

The four layers of the plan (`foundation/`, `kernels/`, `solvers/`,
`engine/`) and the build are created by work package S3.

## Licence

Apache-2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
