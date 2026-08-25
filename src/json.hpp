#pragma once

#include "options.hpp"
#include "process.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace jobrunner {

std::string json_escape(std::string_view value);
void write_json_summary(const std::string& path,
                        const Options& options,
                        const std::vector<RunResult>& attempts);

}  // namespace jobrunner
