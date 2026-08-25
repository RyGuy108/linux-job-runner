#include "json.hpp"
#include "options.hpp"

#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& description) {
  if (!condition) {
    std::cerr << "FAIL: " << description << '\n';
    ++failures;
  }
}

void expect_parse_error(const std::vector<std::string>& arguments,
                        const std::string& description) {
  try {
    (void)jobrunner::parse_options(arguments);
    check(false, description);
  } catch (const jobrunner::ParseError&) {
    check(true, description);
  }
}

void test_defaults() {
  const auto options = jobrunner::parse_options({"--", "printf", "hello world"});
  check(!options.timeout.has_value(), "timeout is disabled by default");
  check(options.grace_period == std::chrono::milliseconds(2000),
        "default grace period is two seconds");
  check(options.restarts == 0, "restarts default to zero");
  check(options.command.size() == 2 && options.command[1] == "hello world",
        "command arguments are preserved");
}

void test_all_options() {
  const auto options = jobrunner::parse_options({
      "--timeout", "1.25", "--grace-period", "0.1", "--restarts", "3",
      "--memory-limit-mb", "64", "--cpu-limit", "2", "--log", "run.log",
      "--json-summary", "run.json", "--no-tee", "--", "program", "--flag"});
  check(options.timeout == std::chrono::milliseconds(1250),
        "fractional timeout is parsed");
  check(options.grace_period == std::chrono::milliseconds(100),
        "fractional grace period is parsed");
  check(options.restarts == 3, "restart count is parsed");
  check(options.memory_limit_bytes == 64ULL * 1024ULL * 1024ULL,
        "memory limit is converted to bytes");
  check(options.cpu_limit_seconds == 2, "CPU limit is parsed");
  check(!options.tee_output, "tee can be disabled");
  check(options.command[1] == "--flag", "child options follow the separator");
}

void test_invalid_options() {
  expect_parse_error({}, "a command is required");
  expect_parse_error({"echo", "hello"}, "the separator is required");
  expect_parse_error({"--timeout", "0", "--", "true"},
                     "zero timeout is rejected");
  expect_parse_error({"--restarts", "-1", "--", "true"},
                     "negative restart count is rejected");
  expect_parse_error({"--unknown", "--", "true"},
                     "unknown runner options are rejected");
  expect_parse_error({"--"}, "an empty command is rejected");
  expect_parse_error(
      {"--log", "run.out", "--json-summary", "run.out", "--", "true"},
      "the log and JSON summary cannot use the same path");
}

void test_json_escape() {
  check(jobrunner::json_escape("a\n\"b\\c\t") == "a\\n\\\"b\\\\c\\t",
        "JSON special characters are escaped");
  check(jobrunner::json_escape(std::string("x\x01y", 3)) == "x\\u0001y",
        "JSON control bytes use unicode escapes");
}

}  // namespace

int main() {
  test_defaults();
  test_all_options();
  test_invalid_options();
  test_json_escape();
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "all unit tests passed\n";
  return 0;
}
