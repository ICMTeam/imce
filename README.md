# IMCE

The intelligent multiscale computing engine. Given a mathematical problem,
quantities of interest, target accuracies and a compute budget, IMCE chooses
an admissible low-cost strategy, runs it on CPU or CUDA, and assesses the
result with a posteriori evidence.

| Read | For |
|---|---|
| [docs/PLAN.md](docs/PLAN.md) | Goal, scope, decisions and gates (v1.0 by 7 March 2027) |
| [docs/STATUS.md](docs/STATUS.md) | Live progress: nodes, gates, critical path, recent events |
| [docs/OS.md](docs/OS.md) | How the engine is built: the development operating system |
| [docs/architecture/](docs/architecture/README.md) | Layers, the 27 modules and rules R1–R12 |
| [docs/mathematics/](docs/mathematics/benchmarks.md) | Benchmarks, error evidence and cost |

```console
tools/imce-os status        # progress
tools/imce-os next          # what is ready
tools/autodev.sh            # run the autonomous development loop
```

Licence: Apache-2.0. See [NOTICE](NOTICE).
