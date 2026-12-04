# IMCE

IMCE is the intelligent multiscale computing engine of the ICM project: given a
kinetic problem, a target accuracy and a compute budget, it returns a solution
strategy, the computed results, and an assessment of their error and cost.

The repository is private during development. Version 1.0 is planned for
5 December 2027.

The proposed first engine milestone runs two numerical methods on one
periodic transport problem, chooses within a budget and checks an exact
observable. The roadmap then extends the same workflow to radiation,
plasma and BGK. The repository currently contains planning and workflow
tools. [Architecture proposal](docs/decisions/0009-vertical-integration.md)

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
