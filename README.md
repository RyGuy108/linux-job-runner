# Linux Job Runner

A C++20 command-line supervisor for running jobs with timeouts, output capture, and resource limits. It can retry failed jobs and report exit status, runtime, CPU time, and peak memory for each attempt.

## See it run

These are real runs of `job_runner` on Linux, built with the commands below. The workload binary is `examples/test_workload.cpp`, which the build produces as `job_runner_test_workload`.

![Two timed-out jobs: one stops on SIGTERM, one ignores it and is killed with SIGKILL after the grace period](docs/images/timeout-escalation.png)

1. **Timeout:** after the 1 second timeout, the runner sends SIGTERM to the child's whole process group.
2. **Graceful stop:** `sleep` exits on SIGTERM, so the attempt is reported as `timed_out` with exit code 143 (128 + 15).
3. **Escalation:** this job ignores SIGTERM, so after the 0.5 second grace period the runner sends SIGKILL.
4. **JSON summary:** the `--json-summary` file records the status, the killing signal (9) and the runtime.

![A job that fails twice and succeeds on the third attempt with --restarts 2](docs/images/restarts.png)

1. **Failed attempt:** the workload exits with code 7 and the attempt is marked `failed`.
2. **Restart:** the runner starts a new attempt because `--restarts 2` allows two more tries.
3. **Success:** the third attempt exits 0, so the job finishes as `succeeded`.
4. **Per-attempt record:** the JSON summary keeps every attempt with its own status and exit code.

![CPU-time and memory limits stopping a busy loop and a large allocation](docs/images/resource-limits.png)

1. **CPU limit:** `--cpu-limit 1` stops a 5 second busy loop after about 1 second of CPU time with SIGXCPU (exit code 152).
2. **Memory limit:** with `--memory-limit-mb 128`, a 512 MB allocation fails with `std::bad_alloc` and the attempt is marked `failed`.
3. **Within the limit:** an 8 MB allocation under the same limit succeeds.
4. **Peak memory:** the summary reports the child's peak RSS, collected with `wait4`.

To reproduce, build as shown below and run the commands at the top of each image from the repository root.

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
