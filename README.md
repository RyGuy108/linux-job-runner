# Mini Linux Job Runner

A small C++20 command-line process supervisor built to demonstrate practical
Linux systems programming. It starts a command with `fork`/`execvp`, captures
both output streams through pipes, enforces wall-clock and resource limits,
forwards shutdown signals to the complete process group, reaps the child with
`wait4`, and records a machine-readable result.

```console
$ ./build/job_runner --timeout 10 --log logs/run.log \
    --json-summary logs/run.json -- python3 train.py --epochs 3
[job_runner] attempt 1, PID 4821: python3 train.py --epochs 3
...
[job_runner] attempt 1 finished: status=succeeded, exit_code=0, runtime=1.284s

Job: python3 train.py --epochs 3
Attempts: 1
Final PID: 4821
Status: succeeded
Runtime: 1.284 seconds
Exit code: 0
Peak RSS: 14832 KiB
Log: logs/run.log
JSON summary: logs/run.json
```

The project has no runtime dependencies beyond a Linux/POSIX C library and the
C++ standard library.

## Features

- Executes an arbitrary command without invoking a shell
- Preserves every child argument exactly, including spaces and leading dashes
- Captures stdout and stderr concurrently with nonblocking pipes
- Mirrors each stream to the corresponding terminal stream while optionally
  saving a combined log
- Enforces a wall-clock timeout with `SIGTERM`, a configurable grace period,
  and `SIGKILL` escalation
- Handles `Ctrl+C`, `SIGTERM`, and `SIGHUP` by forwarding the signal to the
  child's process group
- Restarts failed, signaled, or timed-out jobs a bounded number of times
- Applies per-attempt address-space and CPU-time limits with `setrlimit`
- Reports the real exit status, signal, runtime, user/system CPU time, and peak
  resident memory for every attempt
- Writes an atomic JSON summary suitable for scripts and CI systems
- Includes unit tests, integration tests, sanitizer support, and Ubuntu CI

## Build and test

Requirements: CMake 3.20 or newer and a C++20 compiler. The implementation is
intended for Linux and is also testable on macOS for development.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

To run AddressSanitizer and UndefinedBehaviorSanitizer:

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
  --restarts COUNT          Restart after failure up to COUNT times
  --memory-limit-mb MB      Address-space limit for the child
  --cpu-limit SECONDS       CPU-time limit for the child
  --log PATH                Save combined stdout, stderr, and events
  --json-summary PATH       Write a structured summary of all attempts
  --no-tee                  Capture output without mirroring it
  -h, --help                Show help
  --version                 Show the version
```

The `--` separator is required. Everything after it belongs to the child, so a
child option can never be mistaken for a runner option. The runner calls
`execvp` directly: shell syntax such as pipes, redirections, and wildcard
expansion is not interpreted. When shell behavior is intentional, make the
shell explicit:

```bash
./build/job_runner -- sh -c 'producer | consumer > result.txt'
```

### Common examples

Run a command and report its result:

```bash
./build/job_runner -- ls -la
```

Capture output and metadata:

```bash
./build/job_runner --log logs/build.log \
  --json-summary logs/build.json -- make -j4
```

Give each attempt five seconds, wait 500 ms after `SIGTERM`, and retry twice:

```bash
./build/job_runner --timeout 5 --grace-period 0.5 --restarts 2 \
  -- ./possibly_flaky_job input.txt
```

Limit a child to 512 MiB of virtual address space and 30 seconds of CPU time:

```bash
./build/job_runner --memory-limit-mb 512 --cpu-limit 30 -- ./worker
```

## Exit behavior

The runner returns the final attempt's real status:

| Situation | Exit code |
| --- | ---: |
| Child exits normally | Child's exit code |
| Child ends from signal `N` | `128 + N` |
| Command is not found | `127` |
| Runner CLI error | `2` |
| Runner internal error | `1` |

For example, a process that accepts the timeout's `SIGTERM` produces `143`;
one that ignores it and requires `SIGKILL` produces `137`. The JSON `status`
still says `timed_out`, preserving the reason the runner initiated shutdown.
An interrupted run commonly returns `130` after `Ctrl+C`.

## How it works

### Process creation and output capture

Before `fork`, the parent creates independent stdout and stderr pipes. The
child creates a new process group, installs default signal behavior, connects
the pipe write ends with `dup2`, applies resource limits, and replaces itself
with the requested program using `execvp`.

The parent closes its write ends and marks both read ends nonblocking. It uses
`poll` and drains both streams in the same event loop. This matters: reading one
stream to completion before touching the other can deadlock when the neglected
pipe fills. Captured bytes are written to their original terminal descriptor
and, when requested, to one combined log in arrival order.

### Timeouts and signals

Every attempt uses a monotonic-clock deadline. At the deadline, the parent sends
`SIGTERM` to the negative process-group ID, which targets the child and its
ordinary descendants. If the group remains alive after `--grace-period`, the
parent sends `SIGKILL`.

The runner's signal handlers only store a `sig_atomic_t`, which is safe inside a
signal handler. The normal event loop observes it, forwards the original signal
to the process group, and performs the same grace-period escalation. No complex
C++ code, allocation, or logging runs in signal-handler context.

### Exit status and zombie prevention

The parent calls nonblocking `wait4` while it services output. Once the child
finishes, `wait4` both reaps it and returns per-child resource usage. This avoids
zombie processes and avoids the cumulative accounting problem of
`getrusage(RUSAGE_CHILDREN)` when restarts are enabled. The pipes receive a short
final drain window so an unrelated descendant holding an inherited descriptor
cannot stall the runner forever.

### Resource limits

`--memory-limit-mb` sets `RLIMIT_AS`, limiting virtual address space rather than
resident memory. `--cpu-limit` sets `RLIMIT_CPU`; it is CPU time, not elapsed
wall time. Both limits are installed in the child before `execvp` and are
inherited by its descendants. Exact behavior near a limit is controlled by the
Linux kernel and the child runtime—for example, an allocator may report failure
before the kernel sends a signal.

## JSON output

The summary contains the requested command, final outcome, and one object per
attempt. It is written to a temporary sibling file and renamed into place, so a
reader does not observe a partially written document.

```json
{
  "schema_version": 1,
  "command": ["python3", "train.py"],
  "requested_restarts": 1,
  "attempt_count": 1,
  "final_status": "succeeded",
  "final_exit_code": 0,
  "log_path": "logs/run.log",
  "attempts": [
    {
      "attempt": 1,
      "pid": 4821,
      "started_at": "2026-08-24T18:20:15Z",
      "status": "succeeded",
      "exit_code": 0,
      "signal": null,
      "runtime_seconds": 1.284212,
      "user_cpu_seconds": 0.031105,
      "system_cpu_seconds": 0.009331,
      "max_rss_kb": 14832
    }
  ]
}
```

## Test coverage

The CTest suite covers:

- CLI parsing, invalid input, argument preservation, and JSON escaping
- stdout/stderr capture and a two-megabyte bidirectional pipe stress case
- graceful timeout (`SIGTERM`) and forced timeout (`SIGKILL`)
- process-group escalation when a descendant ignores `SIGTERM`
- failure followed by two restarts and eventual success
- `Ctrl+C` forwarding, process termination, and JSON status reporting
- CPU-limit enforcement with `RLIMIT_CPU`/`SIGXCPU`
- Linux address-space-limit enforcement with `RLIMIT_AS`

The GitHub Actions workflow runs the suite on Ubuntu in both an optimized build
and a Debug build with ASan and UBSan.

## Project layout

```text
linux-job-runner/
├── .github/workflows/linux.yml
├── examples/test_workload.cpp
├── scripts/
│   ├── test_basic.sh
│   ├── test_limits.sh
│   ├── test_memory_limit.sh
│   ├── test_restart.sh
│   ├── test_signal.sh
│   └── test_timeout.sh
├── src/
│   ├── json.cpp/.hpp
│   ├── logger.cpp/.hpp
│   ├── main.cpp
│   ├── options.cpp/.hpp
│   └── process.cpp/.hpp
├── tests/unit_tests.cpp
├── CMakeLists.txt
└── README.md
```

## Deliberate scope limits

- This is a foreground runner, not a daemon or a persistent job queue.
- The log combines stdout and stderr in observed arrival order; it does not add
  line prefixes that could corrupt binary output.
- A descendant that deliberately creates a new session can escape the original
  process group. Full containment of hostile workloads requires Linux cgroups,
  namespaces, or a container runtime.
- `RLIMIT_AS` is intentionally simple and is not a substitute for cgroup memory
  accounting.

These limits keep the project focused on the core Linux process model while
leaving clear extension points for cgroups, concurrency, and persistent job
state.
