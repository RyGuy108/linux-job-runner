#include "json.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace jobrunner {
namespace {

std::string iso8601(std::chrono::system_clock::time_point time) {
  const std::time_t value = std::chrono::system_clock::to_time_t(time);
  std::tm utc{};
  ::gmtime_r(&value, &utc);
  std::ostringstream output;
  output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
  return output.str();
}

void write_optional_string(std::ostream& output,
                           const std::optional<std::string>& value) {
  if (value) {
    output << '"' << json_escape(*value) << '"';
  } else {
    output << "null";
  }
}

}  // namespace

std::string json_escape(std::string_view value) {
  std::ostringstream output;
  output << std::hex << std::setfill('0');
  for (const char raw_character : value) {
    const auto character = static_cast<unsigned char>(raw_character);
    switch (character) {
      case '"':
        output << "\\\"";
        break;
      case '\\':
        output << "\\\\";
        break;
      case '\b':
        output << "\\b";
        break;
      case '\f':
        output << "\\f";
        break;
      case '\n':
        output << "\\n";
        break;
      case '\r':
        output << "\\r";
        break;
      case '\t':
        output << "\\t";
        break;
      default:
        if (character < 0x20) {
          output << "\\u" << std::setw(4) << static_cast<int>(character);
        } else {
          output << static_cast<char>(character);
        }
    }
  }
  return output.str();
}

void write_json_summary(const std::string& path,
                        const Options& options,
                        const std::vector<RunResult>& attempts) {
  if (attempts.empty()) {
    throw std::runtime_error("cannot write a summary without an attempt");
  }

  const std::filesystem::path target(path);
  if (target.has_parent_path()) {
    std::filesystem::create_directories(target.parent_path());
  }
  const std::filesystem::path temporary = target.string() + ".tmp";
  std::ofstream output(temporary, std::ios::out | std::ios::trunc | std::ios::binary);
  if (!output) {
    throw std::runtime_error("cannot open JSON summary: " + path);
  }

  const RunResult& final = attempts.back();
  output << "{\n"
         << "  \"schema_version\": 1,\n"
         << "  \"command\": [";
  for (std::size_t index = 0; index < options.command.size(); ++index) {
    if (index != 0) {
      output << ", ";
    }
    output << '"' << json_escape(options.command[index]) << '"';
  }
  output << "],\n"
         << "  \"requested_restarts\": " << options.restarts << ",\n"
         << "  \"attempt_count\": " << attempts.size() << ",\n"
         << "  \"final_status\": \"" << to_string(final.status) << "\",\n"
         << "  \"final_exit_code\": " << final.exit_code << ",\n"
         << "  \"log_path\": ";
  write_optional_string(output, options.log_path);
  output << ",\n  \"attempts\": [\n";

  for (std::size_t index = 0; index < attempts.size(); ++index) {
    const RunResult& attempt = attempts[index];
    output << "    {\n"
           << "      \"attempt\": " << attempt.attempt << ",\n"
           << "      \"pid\": " << attempt.pid << ",\n"
           << "      \"started_at\": \"" << iso8601(attempt.started_at) << "\",\n"
           << "      \"status\": \"" << to_string(attempt.status) << "\",\n"
           << "      \"exit_code\": " << attempt.exit_code << ",\n"
           << "      \"signal\": ";
    if (attempt.termination_signal) {
      output << *attempt.termination_signal;
    } else {
      output << "null";
    }
    output << ",\n"
           << "      \"runtime_seconds\": " << std::fixed << std::setprecision(6)
           << attempt.runtime.count() << ",\n"
           << "      \"user_cpu_seconds\": " << attempt.user_cpu_seconds << ",\n"
           << "      \"system_cpu_seconds\": " << attempt.system_cpu_seconds << ",\n"
           << "      \"max_rss_kb\": " << attempt.max_rss_kb << "\n"
           << "    }" << (index + 1 == attempts.size() ? "\n" : ",\n");
  }
  output << "  ]\n}\n";
  output.close();
  if (!output) {
    throw std::runtime_error("failed while writing JSON summary: " + path);
  }

  std::error_code error;
  std::filesystem::rename(temporary, target, error);
  if (error) {
    // Some filesystems do not replace an existing destination with rename.
    std::filesystem::remove(target, error);
    error.clear();
    std::filesystem::rename(temporary, target, error);
  }
  if (error) {
    std::filesystem::remove(temporary);
    throw std::runtime_error("cannot finalize JSON summary: " + error.message());
  }
}

}  // namespace jobrunner
