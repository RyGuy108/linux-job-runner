#include "process.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace jobrunner {
namespace {

using SteadyClock = std::chrono::steady_clock;

struct Pipe {
  int read_end{-1};
  int write_end{-1};
};

Pipe create_pipe() {
  int descriptors[2];
  if (::pipe(descriptors) < 0) {
    throw std::system_error(errno, std::generic_category(), "pipe");
  }

  Pipe result{descriptors[0], descriptors[1]};
  try {
    for (int* descriptor : {&result.read_end, &result.write_end}) {
      // Keep the pipe away from descriptors used by dup2 in the child. This
      // also works when the runner itself starts with stdin/stdout/stderr
      // closed and pipe() returns one of 0, 1, or 2.
      if (*descriptor <= STDERR_FILENO) {
        const int replacement = ::fcntl(*descriptor, F_DUPFD_CLOEXEC, 3);
        if (replacement < 0) {
          throw std::system_error(errno, std::generic_category(),
                                  "fcntl(F_DUPFD_CLOEXEC)");
        }
        ::close(*descriptor);
        *descriptor = replacement;
        continue;
      }

      const int flags = ::fcntl(*descriptor, F_GETFD);
      if (flags < 0 ||
          ::fcntl(*descriptor, F_SETFD, flags | FD_CLOEXEC) < 0) {
        throw std::system_error(errno, std::generic_category(),
                                "fcntl(FD_CLOEXEC)");
      }
    }
  } catch (...) {
    if (result.read_end >= 0) {
      ::close(result.read_end);
    }
    if (result.write_end >= 0) {
      ::close(result.write_end);
    }
    throw;
  }
  return result;
}

void close_if_open(int& descriptor) {
  if (descriptor >= 0) {
    ::close(descriptor);
    descriptor = -1;
  }
}

void set_nonblocking(int descriptor) {
  const int flags = ::fcntl(descriptor, F_GETFL);
  if (flags < 0 || ::fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) < 0) {
    throw std::system_error(errno, std::generic_category(), "fcntl(O_NONBLOCK)");
  }
}

void child_error(const char* prefix) {
  const int saved_errno = errno;
  ::write(STDERR_FILENO, "job_runner: ", 12);
  ::write(STDERR_FILENO, prefix, std::strlen(prefix));
  ::write(STDERR_FILENO, ": ", 2);
  const char* message = std::strerror(saved_errno);
  ::write(STDERR_FILENO, message, std::strlen(message));
  ::write(STDERR_FILENO, "\n", 1);
}

void reset_child_signals() {
  struct sigaction action {};
  action.sa_handler = SIG_DFL;
  sigemptyset(&action.sa_mask);
  ::sigaction(SIGINT, &action, nullptr);
  ::sigaction(SIGTERM, &action, nullptr);
  ::sigaction(SIGHUP, &action, nullptr);
}

[[noreturn]] void execute_child(const Options& options,
                                Pipe standard_output,
                                Pipe standard_error) {
  if (::setpgid(0, 0) < 0) {
    child_error("setpgid");
    _exit(126);
  }
  reset_child_signals();

  if (::dup2(standard_output.write_end, STDOUT_FILENO) < 0 ||
      ::dup2(standard_error.write_end, STDERR_FILENO) < 0) {
    child_error("dup2");
    _exit(126);
  }
  close_if_open(standard_output.read_end);
  close_if_open(standard_output.write_end);
  close_if_open(standard_error.read_end);
  close_if_open(standard_error.write_end);

  if (options.memory_limit_bytes) {
    const rlim_t limit = static_cast<rlim_t>(*options.memory_limit_bytes);
    const struct rlimit resource_limit { limit, limit };
    if (::setrlimit(RLIMIT_AS, &resource_limit) < 0) {
      child_error("setrlimit(RLIMIT_AS)");
      _exit(126);
    }
  }
  if (options.cpu_limit_seconds) {
    const rlim_t soft_limit = static_cast<rlim_t>(*options.cpu_limit_seconds);
    const rlim_t hard_limit = soft_limit + 1;
    const struct rlimit resource_limit { soft_limit, hard_limit };
    if (::setrlimit(RLIMIT_CPU, &resource_limit) < 0) {
      child_error("setrlimit(RLIMIT_CPU)");
      _exit(126);
    }
  }

  std::vector<char*> arguments;
  arguments.reserve(options.command.size() + 1);
  for (const std::string& argument : options.command) {
    arguments.push_back(const_cast<char*>(argument.c_str()));
  }
  arguments.push_back(nullptr);
  ::execvp(arguments.front(), arguments.data());
  const int exec_error = errno;
  child_error("execvp");
  _exit(exec_error == ENOENT ? 127 : 126);
}

void signal_process_group(pid_t pid, int signal_number) {
  if (::kill(-pid, signal_number) < 0 && errno != ESRCH) {
    throw std::system_error(errno, std::generic_category(), "kill");
  }
}

void terminate_during_startup(pid_t pid) {
  if (::kill(-pid, SIGKILL) == 0) {
    return;
  }
  if (::kill(pid, SIGKILL) < 0 && errno != ESRCH) {
    throw std::system_error(errno, std::generic_category(), "kill");
  }
}

bool process_group_exists(pid_t pid) {
  if (::kill(-pid, 0) == 0) {
    return true;
  }
  return errno == EPERM;
}

void drain_pipe(int& descriptor, OutputStream stream, Logger& logger) {
  std::array<char, 16384> buffer{};
  while (descriptor >= 0) {
    const ssize_t count = ::read(descriptor, buffer.data(), buffer.size());
    if (count > 0) {
      logger.output(stream,
                    std::string_view(buffer.data(), static_cast<std::size_t>(count)));
      continue;
    }
    if (count == 0) {
      close_if_open(descriptor);
      return;
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return;
    }
    close_if_open(descriptor);
    return;
  }
}

double timeval_seconds(const timeval& value) {
  return static_cast<double>(value.tv_sec) +
         static_cast<double>(value.tv_usec) / 1'000'000.0;
}

long max_rss_kilobytes(const rusage& usage) {
#ifdef __APPLE__
  return usage.ru_maxrss / 1024;
#else
  return usage.ru_maxrss;
#endif
}

int poll_timeout_ms(const SteadyClock::time_point now,
                    const std::optional<SteadyClock::time_point>& timeout_deadline,
                    const std::optional<SteadyClock::time_point>& kill_deadline,
                    const std::optional<SteadyClock::time_point>& drain_deadline) {
  auto wait = std::chrono::milliseconds(50);
  for (const auto& deadline : {timeout_deadline, kill_deadline, drain_deadline}) {
    if (deadline) {
      const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
          *deadline - now);
      wait = std::min(wait, std::max(std::chrono::milliseconds(0), remaining));
    }
  }
  return static_cast<int>(wait.count());
}

}  // namespace

ProcessRunner::ProcessRunner(const Options& options, Logger& logger)
    : options_(options), logger_(logger) {}

RunResult ProcessRunner::run(std::size_t attempt,
                             const std::function<int()>& pending_signal) {
  Pipe standard_output = create_pipe();
  Pipe standard_error;
  try {
    standard_error = create_pipe();
  } catch (...) {
    close_if_open(standard_output.read_end);
    close_if_open(standard_output.write_end);
    throw;
  }

  const auto started_steady = SteadyClock::now();
  RunResult result;
  result.attempt = attempt;
  result.started_at = std::chrono::system_clock::now();

  const pid_t pid = ::fork();
  if (pid < 0) {
    const int saved_errno = errno;
    close_if_open(standard_output.read_end);
    close_if_open(standard_output.write_end);
    close_if_open(standard_error.read_end);
    close_if_open(standard_error.write_end);
    throw std::system_error(saved_errno, std::generic_category(), "fork");
  }
  if (pid == 0) {
    execute_child(options_, standard_output, standard_error);
  }

  result.pid = pid;
  close_if_open(standard_output.write_end);
  close_if_open(standard_error.write_end);
  try {
    set_nonblocking(standard_output.read_end);
    set_nonblocking(standard_error.read_end);
  } catch (...) {
    terminate_during_startup(pid);
    ::waitpid(pid, nullptr, 0);
    close_if_open(standard_output.read_end);
    close_if_open(standard_error.read_end);
    throw;
  }

  // The child also calls setpgid. This parent-side call closes the race between
  // fork and a signal arriving before the child has initialized its group.
  if (::setpgid(pid, pid) < 0 && errno != EACCES && errno != EEXIST &&
      errno != ESRCH) {
    const int saved_errno = errno;
    terminate_during_startup(pid);
    ::waitpid(pid, nullptr, 0);
    close_if_open(standard_output.read_end);
    close_if_open(standard_error.read_end);
    throw std::system_error(saved_errno, std::generic_category(), "setpgid");
  }

  logger_.event("attempt " + std::to_string(attempt) + ", PID " +
                std::to_string(pid) + ": " + format_command(options_.command));

  const std::optional<SteadyClock::time_point> timeout_deadline =
      options_.timeout
          ? std::optional<SteadyClock::time_point>(started_steady + *options_.timeout)
          : std::nullopt;
  std::optional<SteadyClock::time_point> kill_deadline;
  std::optional<SteadyClock::time_point> drain_deadline;
  bool timed_out = false;
  bool interrupted = false;
  bool reaped = false;
  int wait_status = 0;
  struct rusage resource_usage {};

  const auto reap_nonblocking = [&] {
    if (reaped) {
      return;
    }
    const pid_t waited = ::wait4(pid, &wait_status, WNOHANG, &resource_usage);
    if (waited == pid) {
      reaped = true;
      drain_deadline = SteadyClock::now() + std::chrono::milliseconds(250);
      return;
    }
    if (waited >= 0 || errno == EINTR) {
      return;
    }

    const int wait_error = errno;
    signal_process_group(pid, SIGKILL);
    while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
    close_if_open(standard_output.read_end);
    close_if_open(standard_error.read_end);
    throw std::system_error(wait_error, std::generic_category(), "wait4");
  };

  while (true) {
    // Reap first so a child that exited just before its deadline is not
    // misclassified as having timed out.
    reap_nonblocking();
    const auto before_poll = SteadyClock::now();

    if (!reaped) {
      const int received_signal = pending_signal();
      if (received_signal != 0 && !interrupted && !timed_out) {
        interrupted = true;
        logger_.event("forwarding signal " + std::to_string(received_signal) +
                      " to process group " + std::to_string(pid));
        signal_process_group(pid, received_signal);
        kill_deadline = before_poll + options_.grace_period;
      } else if (timeout_deadline && before_poll >= *timeout_deadline &&
                 !timed_out && !interrupted) {
        timed_out = true;
        logger_.event("timeout reached; sending SIGTERM to process group " +
                      std::to_string(pid));
        signal_process_group(pid, SIGTERM);
        kill_deadline = before_poll + options_.grace_period;
      }
    }

    // The leader can exit after SIGTERM while a descendant ignores it. Keep
    // supervising the entire process group through the grace period.
    if (kill_deadline) {
      if (!process_group_exists(pid)) {
        kill_deadline.reset();
      } else if (before_poll >= *kill_deadline) {
        logger_.event("grace period expired; sending SIGKILL to process group " +
                      std::to_string(pid));
        signal_process_group(pid, SIGKILL);
        kill_deadline.reset();
      }
    }

    std::array<pollfd, 2> poll_descriptors{{
        {standard_output.read_end, POLLIN, 0},
        {standard_error.read_end, POLLIN, 0},
    }};
    const int poll_result = ::poll(poll_descriptors.data(), poll_descriptors.size(),
                                   poll_timeout_ms(before_poll,
                                                   timed_out || interrupted
                                                       ? std::nullopt
                                                       : timeout_deadline,
                                                   kill_deadline, drain_deadline));
    if (poll_result < 0 && errno != EINTR) {
      signal_process_group(pid, SIGKILL);
    }

    if (standard_output.read_end >= 0 &&
        (poll_descriptors[0].revents & (POLLIN | POLLHUP | POLLERR))) {
      drain_pipe(standard_output.read_end, OutputStream::standard_output, logger_);
    }
    if (standard_error.read_end >= 0 &&
        (poll_descriptors[1].revents & (POLLIN | POLLHUP | POLLERR))) {
      drain_pipe(standard_error.read_end, OutputStream::standard_error, logger_);
    }

    reap_nonblocking();

    if (reaped) {
      drain_pipe(standard_output.read_end, OutputStream::standard_output, logger_);
      drain_pipe(standard_error.read_end, OutputStream::standard_error, logger_);
      if (drain_deadline && SteadyClock::now() >= *drain_deadline) {
        close_if_open(standard_output.read_end);
        close_if_open(standard_error.read_end);
      }
    }

    const bool waiting_for_group = kill_deadline && process_group_exists(pid);
    if (reaped && standard_output.read_end < 0 && standard_error.read_end < 0 &&
        !waiting_for_group) {
      break;
    }
  }

  result.runtime = SteadyClock::now() - started_steady;
  result.user_cpu_seconds = timeval_seconds(resource_usage.ru_utime);
  result.system_cpu_seconds = timeval_seconds(resource_usage.ru_stime);
  result.max_rss_kb = max_rss_kilobytes(resource_usage);

  if (WIFEXITED(wait_status)) {
    result.exit_code = WEXITSTATUS(wait_status);
    result.status = result.exit_code == 0 ? RunStatus::succeeded : RunStatus::failed;
  } else if (WIFSIGNALED(wait_status)) {
    result.termination_signal = WTERMSIG(wait_status);
    result.exit_code = 128 + *result.termination_signal;
    result.status = RunStatus::signaled;
  }
  if (timed_out) {
    result.status = RunStatus::timed_out;
  } else if (interrupted) {
    result.status = RunStatus::interrupted;
  }

  std::ostringstream completion;
  completion << "attempt " << attempt << " finished: status="
             << to_string(result.status) << ", exit_code=" << result.exit_code
             << ", runtime=" << std::fixed << std::setprecision(3)
             << result.runtime.count() << "s";
  logger_.event(completion.str());
  return result;
}

std::string to_string(RunStatus status) {
  switch (status) {
    case RunStatus::succeeded:
      return "succeeded";
    case RunStatus::failed:
      return "failed";
    case RunStatus::signaled:
      return "signaled";
    case RunStatus::timed_out:
      return "timed_out";
    case RunStatus::interrupted:
      return "interrupted";
  }
  return "unknown";
}

std::string format_command(const std::vector<std::string>& command) {
  std::ostringstream output;
  bool first = true;
  for (const std::string& argument : command) {
    if (!first) {
      output << ' ';
    }
    first = false;
    const bool needs_quotes = argument.empty() ||
        argument.find_first_of(" \t\n\"'\\$;&|<>*?()[]{}") != std::string::npos;
    if (!needs_quotes) {
      output << argument;
      continue;
    }
    output << '\'';
    for (char character : argument) {
      if (character == '\'') {
        output << "'\\''";
      } else {
        output << character;
      }
    }
    output << '\'';
  }
  return output.str();
}

}  // namespace jobrunner
