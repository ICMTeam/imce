# GPU host

The lead's computer, which runs the CUDA tests (PLAN.md decision 6). Recorded
by unit S1.1 on 4 December 2026. Nothing was installed or changed to produce
this record. Commands ran in a WSL 2 shell (zsh) on that machine. The lead
then installed Clang 21, clang-format 21, clang-tidy 21 and Doxygen as
ADR 0002 decides; their rows were read again after that, the same day.

| Item | Value | Command |
|---|---|---|
| Operating system | Ubuntu 26.04.1 LTS (Resolute Raccoon), x86_64, kernel 6.18.58.1-microsoft-standard-WSL2 | `cat /etc/os-release`; `uname -r` |
| WSL | WSL 3.0.5.0, WSL 2 kernel 6.18.58.1-1, on Windows 10.0.26300.10075 | `wsl.exe --version` |
| CPU | 11th Gen Intel Core i7-11800H @ 2.30GHz; 8 cores, 16 threads, 1 socket | `lscpu` |
| RAM | 15 GiB visible to WSL | `free -h` |
| GPU | NVIDIA GeForce RTX 3060 Laptop GPU, 6144 MiB | `nvidia-smi --query-gpu=name,memory.total,driver_version --format=csv` |
| NVIDIA driver | Windows driver 617.42 (KMD); WSL user-mode driver 615.78.05; CUDA UMD version 13.4 | `nvidia-smi` |
| CUDA Toolkit 13.3 | Package `cuda-toolkit-13-3` 13.3.1-1 in `/usr/local/cuda-13.3`; `nvcc` release 13.3, V13.3.73. `/usr/local/cuda` and `nvcc` on `PATH` point here. | `/usr/local/cuda-13.3/bin/nvcc --version`; `dpkg -l \| grep cuda-toolkit`; `command -v nvcc` |
| CUDA Toolkit 12.9 | Package `cuda-toolkit-12-9` 12.9.2-1 in `/usr/local/cuda-12.9`; `nvcc` release 12.9, V12.9.86 | `/usr/local/cuda-12.9/bin/nvcc --version` |
| GCC | 15.2.0 (`gcc`, `g++`, default); 14.3.0 (`gcc-14`, `g++-14`) | `gcc --version`; `gcc-14 --version` |
| Clang | 21.1.8 (package `clang-21` 1:21.1.8-6ubuntu1), as `clang-21` and `clang++-21`; no unversioned `clang` | `clang-21 --version`; `dpkg -l clang-21`; `command -v clang` |
| clang-format, clang-tidy | 21.1.8, as `clang-format-21` and `clang-tidy-21`; no unversioned names | `clang-format-21 --version`; `clang-tidy-21 --version` |
| MSVC | not installed: Visual Studio Installer is present but lists no instance | `vswhere.exe -all -products '*'` |
| CMake | 4.4.4 | `cmake --version` |
| Ninja | 1.13.2 | `ninja --version` |
| Python | 3.14.4 | `python3 --version` |
| MATLAB | R2025b (25.2.0.2998904) and R2024b Update 6 (24.2.0.2923080), Windows installations. `matlab` in WSL runs R2025b through `~/.local/bin/matlab`. | `cat "/mnt/c/Program Files/MATLAB/R2025b/VersionInfo.xml"` (and `R2024b`) |
| Doxygen | 1.15.0 (package `doxygen` 1.15.0+ds1-1ubuntu3) | `doxygen --version` |
| git | 2.53.0 | `git --version` |
| gh | 2.46.0 | `gh --version` |

Notes:

- `matlab --version` starts the full Windows program and does not return, so
  the version is read from `VersionInfo.xml`.
- The WSL user-mode driver is the one that the Windows driver maps into WSL
  as `libcuda.so` (`/usr/lib/wsl/lib`). NVIDIA's WSL guide says not to
  install a Linux driver inside WSL
  (<https://docs.nvidia.com/cuda/wsl-user-guide/index.html>, read
  4 December 2026).
- `nvcc --list-gpu-arch` from both toolkits lists `compute_86`.

## Device runs from 2027-01-01: the remote test host

Since the M1 layer-end change (ADR 0002, amendment of 2027-01-01) recorded
device runs execute on the remote test host through `tools/imce-os remote
run --device`, not on this machine. What they use, as the runner's log
header records it for each run:

| Item | Value |
|---|---|
| GPU | NVIDIA RTX A6000 (compute capability 8.6), one idle GPU per run, chosen by the runner |
| NVIDIA driver | 550.67 |
| CUDA Toolkit | 12.9.1 (`nvcc` release 12.9, V12.9.86), NVIDIA's redistributable archives in the host's tool directory |
| CUDA host compiler | GCC 14.3.0 (`g++-14`) |
| C++ compilers, CMake, Doxygen | as for the CPU runs: GCC 15.2.0, Clang 21.1.8, CMake 4.4.4, Doxygen 1.15.0 (Ubuntu 26.04 userland, glibc 2.43) |

The pinned versions are in `cmake/toolchain.json`; the host name and its
paths are kept out of the repository (`.imce/remote.env`). A test never
names a GPU model: the claim names the device the record shows.
