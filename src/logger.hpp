#pragma once

#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace jobrunner {

enum class OutputStream { standard_output, standard_error };

class Logger {
 public:
  Logger(const std::optional<std::string>& log_path, bool tee_output);

  void output(OutputStream stream, std::string_view data);
  void event(const std::string& message);
  [[nodiscard]] const std::optional<std::string>& path() const noexcept;

 private:
  void write_log(std::string_view data);

  std::optional<std::string> path_;
  std::ofstream log_;
  bool tee_output_;
};

}  // namespace jobrunner
