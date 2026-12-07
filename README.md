# Linux Job Runner

A C++20 command-line supervisor for running jobs with timeouts, output capture, and resource limits. It can retry failed jobs and report exit status, runtime, CPU time, and peak memory for each attempt.

## How it works

The runner forks a child, puts it in its own process group, and launches the command with `execvp`. The parent drains stdout and stderr through nonblocking pipes using `poll`. Process-group signals clean up descendants on interruption or timeout. The timeout sends `SIGTERM` first and escalates to `SIGKILL` after a grace period. The runner collects exit and usage data with `wait4`.

## Build and run

Use Linux, CMake 3.20+, and a C++20 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

./build/job_runner --timeout 10 --restarts 1 --log run.log \
  --json-summary run.json -- sh -c 'echo hello'
```

Arguments after `--` go directly to the child. Use `./build/job_runner --help` for memory and CPU limits, grace periods, and logging options. The integration tests exercise high-volume output, timeout escalation, and process-group cleanup.
