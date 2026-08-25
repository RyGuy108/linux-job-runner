cmake_minimum_required(VERSION 3.20)

project(linux_job_runner VERSION 1.0.0 LANGUAGES CXX)

option(JOB_RUNNER_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(JOB_RUNNER_BUILD_TESTS "Build the test suite" ON)

add_library(job_runner_core
  src/json.cpp
  src/logger.cpp
  src/options.cpp
  src/process.cpp
)
target_include_directories(job_runner_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(job_runner_core PUBLIC cxx_std_20)

add_executable(job_runner src/main.cpp)
target_link_libraries(job_runner PRIVATE job_runner_core)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(job_runner_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
  target_compile_options(job_runner PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)

  if(JOB_RUNNER_ENABLE_SANITIZERS)
    set(SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(job_runner_core PUBLIC ${SANITIZER_FLAGS})
    target_link_options(job_runner_core PUBLIC -fsanitize=address,undefined)
  endif()
endif()

include(CTest)
if(BUILD_TESTING AND JOB_RUNNER_BUILD_TESTS)
  add_executable(job_runner_unit_tests tests/unit_tests.cpp)
  target_link_libraries(job_runner_unit_tests PRIVATE job_runner_core)
  target_compile_features(job_runner_unit_tests PRIVATE cxx_std_20)

  add_executable(job_runner_test_workload examples/test_workload.cpp)
  target_compile_features(job_runner_test_workload PRIVATE cxx_std_20)

  add_test(NAME unit COMMAND job_runner_unit_tests)

  find_program(BASH_PROGRAM bash REQUIRED)
  set(TEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/integration-output")
  foreach(TEST_NAME basic timeout restart signal limits)
    add_test(
      NAME integration_${TEST_NAME}
      COMMAND "${BASH_PROGRAM}"
              "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_${TEST_NAME}.sh"
              "$<TARGET_FILE:job_runner>"
              "$<TARGET_FILE:job_runner_test_workload>"
              "${TEST_OUTPUT_DIR}"
    )
    set_tests_properties(integration_${TEST_NAME} PROPERTIES TIMEOUT 15)
  endforeach()

  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(
      NAME integration_memory_limit
      COMMAND "${BASH_PROGRAM}"
              "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_memory_limit.sh"
              "$<TARGET_FILE:job_runner>"
              "$<TARGET_FILE:job_runner_test_workload>"
              "${TEST_OUTPUT_DIR}"
    )
    set_tests_properties(integration_memory_limit PROPERTIES TIMEOUT 15)
  endif()
endif()

install(TARGETS job_runner RUNTIME DESTINATION bin)
