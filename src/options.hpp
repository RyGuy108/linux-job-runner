#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace jobrunner {

struct Options {
  std::optional<std::chrono::milliseconds> timeout;
  std::chrono::milliseconds grace_period{2000};
  std::size_t restarts{0};
  std::optional<std::uint64_t> memory_limit_bytes;
  std::optional<unsigned int> cpu_limit_seconds;
  std::optional<std::string> log_path;
  std::optional<std::string> json_summary_path;
  bool tee_output{true};
  bool show_help{false};
  bool show_version{false};
  std::vector<std::string> command;
};

class ParseError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

Options parse_options(const std::vector<std::string>& arguments);
std::string usage(const std::string& program_name);

}  // namespace jobrunner
