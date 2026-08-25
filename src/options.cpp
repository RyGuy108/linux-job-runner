#include "options.hpp"

#include <cmath>
#include <limits>
#include <sstream>

namespace jobrunner {
namespace {

std::string require_value(const std::vector<std::string>& arguments,
                          std::size_t& index,
                          const std::string& option) {
  if (index + 1 >= arguments.size()) {
    throw ParseError("missing value for " + option);
  }
  ++index;
  return arguments[index];
}

double parse_nonnegative_double(const std::string& value,
                                const std::string& option,
                                bool allow_zero) {
  std::size_t consumed = 0;
  double parsed = 0.0;
  try {
    parsed = std::stod(value, &consumed);
  } catch (const std::exception&) {
    throw ParseError("invalid value for " + option + ": " + value);
  }

  if (consumed != value.size() || !std::isfinite(parsed) || parsed < 0.0 ||
      (!allow_zero && parsed == 0.0)) {
    throw ParseError("invalid value for " + option + ": " + value);
  }
  return parsed;
}

std::uint64_t parse_unsigned(const std::string& value,
                             const std::string& option) {
  if (value.empty() || value.front() == '-') {
    throw ParseError("invalid value for " + option + ": " + value);
  }

  std::size_t consumed = 0;
  unsigned long long parsed = 0;
  try {
    parsed = std::stoull(value, &consumed);
  } catch (const std::exception&) {
    throw ParseError("invalid value for " + option + ": " + value);
  }
  if (consumed != value.size()) {
    throw ParseError("invalid value for " + option + ": " + value);
  }
  return static_cast<std::uint64_t>(parsed);
}

std::chrono::milliseconds seconds_to_milliseconds(double seconds,
                                                   const std::string& option) {
  const double milliseconds = seconds * 1000.0;
  if (milliseconds >
      static_cast<double>(std::numeric_limits<long long>::max())) {
    throw ParseError("value for " + option + " is too large");
  }
  return std::chrono::milliseconds(
      static_cast<long long>(std::ceil(milliseconds)));
}

}  // namespace

Options parse_options(const std::vector<std::string>& arguments) {
  Options options;
  bool found_separator = false;

  for (std::size_t index = 0; index < arguments.size(); ++index) {
    const std::string& argument = arguments[index];
    if (argument == "--") {
      found_separator = true;
      options.command.assign(arguments.begin() + static_cast<long>(index + 1),
                             arguments.end());
      break;
    }
    if (argument == "--help" || argument == "-h") {
      options.show_help = true;
    } else if (argument == "--version") {
      options.show_version = true;
    } else if (argument == "--timeout") {
      const auto value = require_value(arguments, index, argument);
      options.timeout = seconds_to_milliseconds(
          parse_nonnegative_double(value, argument, false), argument);
    } else if (argument == "--grace-period") {
      const auto value = require_value(arguments, index, argument);
      options.grace_period = seconds_to_milliseconds(
          parse_nonnegative_double(value, argument, true), argument);
    } else if (argument == "--restarts") {
      const auto value = parse_unsigned(
          require_value(arguments, index, argument), argument);
      if (value > 1000) {
        throw ParseError("--restarts must not exceed 1000");
      }
      options.restarts = static_cast<std::size_t>(value);
    } else if (argument == "--memory-limit-mb") {
      const auto value = parse_unsigned(
          require_value(arguments, index, argument), argument);
      if (value == 0 ||
          value > std::numeric_limits<std::uint64_t>::max() / (1024ULL * 1024ULL)) {
        throw ParseError("invalid value for --memory-limit-mb");
      }
      options.memory_limit_bytes = value * 1024ULL * 1024ULL;
    } else if (argument == "--cpu-limit") {
      const auto value = parse_unsigned(
          require_value(arguments, index, argument), argument);
      if (value == 0 || value >= std::numeric_limits<unsigned int>::max()) {
        throw ParseError("invalid value for --cpu-limit");
      }
      options.cpu_limit_seconds = static_cast<unsigned int>(value);
    } else if (argument == "--log") {
      options.log_path = require_value(arguments, index, argument);
      if (options.log_path->empty()) {
        throw ParseError("--log path cannot be empty");
      }
    } else if (argument == "--json-summary") {
      options.json_summary_path = require_value(arguments, index, argument);
      if (options.json_summary_path->empty()) {
        throw ParseError("--json-summary path cannot be empty");
      }
    } else if (argument == "--no-tee") {
      options.tee_output = false;
    } else {
      throw ParseError("unknown option before --: " + argument);
    }
  }

  if ((options.show_help || options.show_version) && !found_separator) {
    return options;
  }
  if (!found_separator) {
    throw ParseError("missing -- separator before the command");
  }
  if (options.command.empty()) {
    throw ParseError("no command supplied after --");
  }
  if (options.log_path && options.json_summary_path &&
      *options.log_path == *options.json_summary_path) {
    throw ParseError("--log and --json-summary must use different paths");
  }
  return options;
}

std::string usage(const std::string& program_name) {
  std::ostringstream output;
  output
      << "Usage: " << program_name << " [options] -- command [arguments...]\n\n"
      << "Run a command, mirror its output, and report how it finished.\n\n"
      << "Options:\n"
      << "  --timeout SECONDS         Wall-clock timeout for each attempt\n"
      << "  --grace-period SECONDS    Delay between TERM and KILL (default: 2)\n"
      << "  --restarts COUNT          Restart after failure up to COUNT times\n"
      << "  --memory-limit-mb MB      Address-space limit for the child\n"
      << "  --cpu-limit SECONDS       CPU-time limit for the child\n"
      << "  --log PATH                Save combined stdout, stderr, and events\n"
      << "  --json-summary PATH       Write a structured summary of all attempts\n"
      << "  --no-tee                  Capture output without mirroring it\n"
      << "  -h, --help                Show this help text\n"
      << "  --version                 Show the version\n";
  return output.str();
}

}  // namespace jobrunner
