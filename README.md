# Mini Linux Job Runner

A C++20 command-line process supervisor for Linux. It launches commands,
captures stdout and stderr, enforces timeouts and resource limits, forwards
signals, restarts failed jobs, and records execution results.

```bash
./build/job_runner --timeout 10 --log run.log \
  --json-summary run.json -- python3 script.py
```

## Features

- Process execution with `fork`, `execvp`, pipes, and `wait4`
- Concurrent stdout and stderr capture with optional terminal mirroring
- Timeouts with `SIGTERM` and `SIGKILL` escalation
- Clean `Ctrl+C`, `SIGTERM`, and `SIGHUP` forwarding to the process group
- Configurable restart count, memory limit, and CPU-time limit
- Exit-code, runtime, CPU-time, and peak-memory reporting
- JSON summaries, integration tests, sanitizers, and Ubuntu CI

## Build and test

Requires CMake 3.20 or newer and a C++20 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Sanitizer build:

```bash
cmake -S . -B build-sanitize \
  -DCMAKE_BUILD_TYPE=Debug \
  -DJOB_RUNNER_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

## Usage

```text
job_runner [options] -- command [arguments...]

  --timeout SECONDS         Wall-clock timeout for each attempt
  --grace-period SECONDS    Delay between TERM and KILL (default: 2)
  --restarts COUNT          Number of retries after failure
  --memory-limit-mb MB      Child address-space limit
  --cpu-limit SECONDS       Child CPU-time limit
  --log PATH                Combined output and event log
  --json-summary PATH       JSON summary for every attempt
  --no-tee                  Do not mirror child output to the terminal
  -h, --help                Show help
  --version                 Show the version
```

The `--` separator is required. Everything after it is passed directly to the
child without shell interpretation.

## Examples

Run a command:

```bash
./build/job_runner -- ls -la
```

Capture logs and structured results:

```bash
./build/job_runner --log logs/run.log \
  --json-summary logs/run.json -- make -j4
```

Apply a timeout and retry twice:

```bash
./build/job_runner --timeout 5 --grace-period 0.5 --restarts 2 \
  -- ./possibly_flaky_job input.txt
```

Apply memory and CPU limits:

```bash
./build/job_runner --memory-limit-mb 512 --cpu-limit 30 -- ./worker
```

## Exit codes

| Situation | Exit code |
| --- | ---: |
| Child exits normally | Child's exit code |
| Child ends from signal `N` | `128 + N` |
| Command not found | `127` |
| Invalid runner arguments | `2` |
| Internal runner error | `1` |

A timeout commonly returns `143` after `SIGTERM` or `137` after forced
`SIGKILL`. `Ctrl+C` commonly returns `130`.

## Implementation

Each job runs in its own process group. The parent uses nonblocking pipes and
`poll` to drain stdout and stderr without deadlocks, a monotonic clock for
timeouts, and `wait4` to reap the child and collect resource usage. Resource
limits are applied with `setrlimit` before `execvp`.

The CTest suite covers argument parsing, output capture, large pipe workloads,
timeouts, process-group cleanup, restarts, signal forwarding, and CPU and memory
limits. GitHub Actions runs Release and ASan/UBSan builds on Ubuntu.
