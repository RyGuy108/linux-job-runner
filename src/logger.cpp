#include "logger.hpp"

#include <cerrno>
#include <filesystem>
#include <stdexcept>

#include <unistd.h>

namespace jobrunner {
namespace {

void write_all(int descriptor, std::string_view data) {
  while (!data.empty()) {
    const ssize_t written = ::write(descriptor, data.data(), data.size());
    if (written > 0) {
      data.remove_prefix(static_cast<std::size_t>(written));
      continue;
    }
    if (written < 0 && errno == EINTR) {
      continue;
    }
    return;
  }
}

}  // namespace

Logger::Logger(const std::optional<std::string>& log_path, bool tee_output)
    : path_(log_path), tee_output_(tee_output) {
  if (!path_) {
    return;
  }

  const std::filesystem::path filesystem_path(*path_);
  if (filesystem_path.has_parent_path()) {
    std::filesystem::create_directories(filesystem_path.parent_path());
  }
  log_.open(filesystem_path, std::ios::out | std::ios::trunc | std::ios::binary);
  if (!log_) {
    throw std::runtime_error("cannot open log file: " + *path_);
  }
}

void Logger::output(OutputStream stream, std::string_view data) {
  if (tee_output_) {
    write_all(stream == OutputStream::standard_output ? STDOUT_FILENO
                                                       : STDERR_FILENO,
              data);
  }
  write_log(data);
}

void Logger::event(const std::string& message) {
  const std::string line = "[job_runner] " + message + "\n";
  write_all(STDERR_FILENO, line);
  write_log(line);
}

const std::optional<std::string>& Logger::path() const noexcept { return path_; }

void Logger::write_log(std::string_view data) {
  if (!log_) {
    return;
  }
  log_.write(data.data(), static_cast<std::streamsize>(data.size()));
  log_.flush();
}

}  // namespace jobrunner
