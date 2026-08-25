#include "json.hpp"
#include "logger.hpp"
#include "options.hpp"
#include "process.hpp"

#include <cerrno>
#include <csignal>
#include <exception>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

volatile std::sig_atomic_t received_signal = 0;

extern "C" void signal_handler(int signal_number) {
  if (received_signal == 0) {
    received_signal = signal_number;
  }
}

class SignalHandlers {
 public:
  SignalHandlers() {
    struct sigaction action {};
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    if (::sigaction(SIGINT, &action, &old_int_) < 0) {
      throw std::system_error(errno, std::generic_category(), "sigaction(SIGINT)");
    }
    if (::sigaction(SIGTERM, &action, &old_term_) < 0) {
      const int saved_errno = errno;
      ::sigaction(SIGINT, &old_int_, nullptr);
      throw std::system_error(saved_errno, std::generic_category(),
                              "sigaction(SIGTERM)");
    }
    if (::sigaction(SIGHUP, &action, &old_hup_) < 0) {
      const int saved_errno = errno;
      ::sigaction(SIGINT, &old_int_, nullptr);
      ::sigaction(SIGTERM, &old_term_, nullptr);
      throw std::system_error(saved_errno, std::generic_category(),
                              "sigaction(SIGHUP)");
    }
  }

  ~SignalHandlers() {
    ::sigaction(SIGINT, &old_int_, nullptr);
    ::sigaction(SIGTERM, &old_term_, nullptr);
    ::sigaction(SIGHUP, &old_hup_, nullptr);
  }

 private:
  struct sigaction old_int_ {};
  struct sigaction old_term_ {};
  struct sigaction old_hup_ {};
};

std::vector<std::string> collect_arguments(int argc, char* argv[]) {
  std::vector<std::string> arguments;
  arguments.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
  for (int index = 1; index < argc; ++index) {
    arguments.emplace_back(argv[index]);
  }
  return arguments;
}

void print_final_summary(const jobrunner::Options& options,
                         const jobrunner::RunResult& result,
                         std::size_t attempt_count) {
  std::cerr << "\nJob: " << jobrunner::format_command(options.command) << '\n'
            << "Attempts: " << attempt_count << '\n'
            << "Final PID: " << result.pid << '\n'
            << "Status: " << jobrunner::to_string(result.status) << '\n'
            << "Runtime: " << std::fixed << std::setprecision(3)
            << result.runtime.count() << " seconds\n"
            << "Exit code: " << result.exit_code << '\n'
            << "Peak RSS: " << result.max_rss_kb << " KiB\n";
  if (options.log_path) {
    std::cerr << "Log: " << *options.log_path << '\n';
  }
  if (options.json_summary_path) {
    std::cerr << "JSON summary: " << *options.json_summary_path << '\n';
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  const std::string program_name = argc > 0 ? argv[0] : "job_runner";
  jobrunner::Options options;
  try {
    options = jobrunner::parse_options(collect_arguments(argc, argv));
  } catch (const jobrunner::ParseError& error) {
    std::cerr << "job_runner: " << error.what() << "\n\n"
              << jobrunner::usage(program_name);
    return 2;
  }

  if (options.show_help) {
    std::cout << jobrunner::usage(program_name);
    return 0;
  }
  if (options.show_version) {
    std::cout << "job_runner 1.0.0\n";
    return 0;
  }

  try {
    received_signal = 0;
    SignalHandlers signal_handlers;
    jobrunner::Logger logger(options.log_path, options.tee_output);
    jobrunner::ProcessRunner runner(options, logger);
    std::vector<jobrunner::RunResult> attempts;
    attempts.reserve(options.restarts + 1);

    for (std::size_t attempt = 1; attempt <= options.restarts + 1; ++attempt) {
      attempts.push_back(runner.run(attempt, [] {
        return static_cast<int>(received_signal);
      }));
      const auto status = attempts.back().status;
      if (status == jobrunner::RunStatus::succeeded ||
          status == jobrunner::RunStatus::interrupted) {
        break;
      }
      if (attempt <= options.restarts) {
        logger.event("restarting after failed attempt");
      }
    }

    if (options.json_summary_path) {
      jobrunner::write_json_summary(*options.json_summary_path, options, attempts);
    }
    print_final_summary(options, attempts.back(), attempts.size());
    return attempts.back().exit_code;
  } catch (const std::exception& error) {
    std::cerr << "job_runner: " << error.what() << '\n';
    return 1;
  }
}
