#pragma once

#include "logger.hpp"
#include "options.hpp"

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <sys/types.h>

namespace jobrunner {

enum class RunStatus {
  succeeded,
  failed,
  signaled,
  timed_out,
  interrupted,
};

struct RunResult {
  std::size_t attempt{0};
  pid_t pid{-1};
  RunStatus status{RunStatus::failed};
  int exit_code{1};
  std::optional<int> termination_signal;
  std::chrono::system_clock::time_point started_at;
  std::chrono::duration<double> runtime{0};
  double user_cpu_seconds{0};
  double system_cpu_seconds{0};
  long max_rss_kb{0};
};

class ProcessRunner {
 public:
  ProcessRunner(const Options& options, Logger& logger);

  RunResult run(std::size_t attempt,
                const std::function<int()>& pending_signal);

 private:
  const Options& options_;
  Logger& logger_;
};

std::string to_string(RunStatus status);
std::string format_command(const std::vector<std::string>& command);

}  // namespace jobrunner
