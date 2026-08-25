#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

namespace {

long parse_number(const std::string& value, const std::string& option) {
  std::size_t consumed = 0;
  const long parsed = std::stol(value, &consumed);
  if (consumed != value.size() || parsed < 0) {
    throw std::runtime_error("invalid value for " + option);
  }
  return parsed;
}

std::string next_value(int argc, char* argv[], int& index) {
  if (index + 1 >= argc) {
    throw std::runtime_error(std::string("missing value for ") + argv[index]);
  }
  return argv[++index];
}

}  // namespace

int main(int argc, char* argv[]) {
  std::string stdout_text;
  std::string stderr_text;
  long sleep_ms = 0;
  long busy_ms = 0;
  long exit_code = 0;
  long output_bytes = 0;
  long allocate_mb = 0;
  std::string state_file;
  long fail_count = 0;
  bool ignore_term = false;
  bool spawn_ignore_term_child = false;

  try {
    for (int index = 1; index < argc; ++index) {
      const std::string argument = argv[index];
      if (argument == "--stdout") {
        stdout_text = next_value(argc, argv, index);
      } else if (argument == "--stderr") {
        stderr_text = next_value(argc, argv, index);
      } else if (argument == "--sleep-ms") {
        sleep_ms = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--busy-ms") {
        busy_ms = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--exit-code") {
        exit_code = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--output-bytes") {
        output_bytes = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--allocate-mb") {
        allocate_mb = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--state-file") {
        state_file = next_value(argc, argv, index);
      } else if (argument == "--fail-count") {
        fail_count = parse_number(next_value(argc, argv, index), argument);
      } else if (argument == "--ignore-term") {
        ignore_term = true;
      } else if (argument == "--spawn-ignore-term-child") {
        spawn_ignore_term_child = true;
      } else {
        throw std::runtime_error("unknown option: " + argument);
      }
    }

    if (ignore_term) {
      std::signal(SIGTERM, SIG_IGN);
    }
    if (spawn_ignore_term_child) {
      const pid_t child = ::fork();
      if (child < 0) {
        throw std::runtime_error("fork failed");
      }
      if (child == 0) {
        std::signal(SIGTERM, SIG_IGN);
        std::this_thread::sleep_for(std::chrono::seconds(5));
        _exit(0);
      }
      std::cout << "descendant_pid=" << child << std::endl;
    }
    if (!stdout_text.empty()) {
      std::cout << stdout_text << '\n';
    }
    if (!stderr_text.empty()) {
      std::cerr << stderr_text << '\n';
    }
    if (output_bytes > 0) {
      const std::string chunk(4096, 'x');
      long remaining = output_bytes;
      while (remaining > 0) {
        const long count = std::min<long>(remaining, static_cast<long>(chunk.size()));
        std::cout.write(chunk.data(), count);
        std::cerr.write(chunk.data(), count);
        remaining -= count;
      }
      std::cout << '\n';
      std::cerr << '\n';
    }

    if (!state_file.empty()) {
      long previous_attempts = 0;
      {
        std::ifstream input(state_file);
        if (input) {
          input >> previous_attempts;
        }
      }
      const long current_attempt = previous_attempts + 1;
      std::ofstream output(state_file, std::ios::trunc);
      output << current_attempt << '\n';
      if (current_attempt <= fail_count) {
        exit_code = 7;
      }
    }

    std::vector<char> allocation;
    if (allocate_mb > 0) {
      allocation.resize(static_cast<std::size_t>(allocate_mb) * 1024U * 1024U);
      for (std::size_t offset = 0; offset < allocation.size(); offset += 4096) {
        allocation[offset] = 1;
      }
    }

    const auto busy_deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(busy_ms);
    while (std::chrono::steady_clock::now() < busy_deadline) {
      // Calling the clock on every iteration makes this a deterministic CPU
      // workload without relying on platform-specific assembly.
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
    return static_cast<int>(exit_code);
  } catch (const std::exception& error) {
    std::cerr << "test_workload: " << error.what() << '\n';
    return 2;
  }
}
