cmake_minimum_required(VERSION 3.16)
project(DistributedRateLimiter VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -DDEBUG -fsanitize=thread")
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")

# Compiler warnings
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter)

# Find threads
find_package(Threads REQUIRED)

# ─── Include directories ───────────────────────────────────────────────────────
include_directories(${CMAKE_SOURCE_DIR}/include)

# ─── Core library sources ──────────────────────────────────────────────────────
set(RATE_LIMITER_SOURCES
    src/rate_limiter/token_bucket.cpp
    src/rate_limiter/sliding_window.cpp
    src/rate_limiter/rate_limiter.cpp
    src/rate_limiter/policy_manager.cpp
    src/http/http_request.cpp
    src/http/http_response.cpp
    src/http/http_server.cpp
    src/scheduler/worker_pool.cpp
    src/scheduler/traffic_scheduler.cpp
    src/benchmark/benchmark.cpp
)

# ─── Build the shared core library ────────────────────────────────────────────
add_library(rate_limiter_core STATIC ${RATE_LIMITER_SOURCES})
target_link_libraries(rate_limiter_core Threads::Threads)
target_include_directories(rate_limiter_core PUBLIC ${CMAKE_SOURCE_DIR}/include)

# ─── Main server executable ────────────────────────────────────────────────────
add_executable(rate_limiter_server src/main.cpp)
target_link_libraries(rate_limiter_server rate_limiter_core Threads::Threads)

# ─── Tests ────────────────────────────────────────────────────────────────────
enable_testing()

add_executable(test_token_bucket tests/test_token_bucket.cpp)
target_link_libraries(test_token_bucket rate_limiter_core Threads::Threads)

add_executable(test_sliding_window tests/test_sliding_window.cpp)
target_link_libraries(test_sliding_window rate_limiter_core Threads::Threads)

add_executable(test_scheduler tests/test_scheduler.cpp)
target_link_libraries(test_scheduler rate_limiter_core Threads::Threads)

add_test(NAME TokenBucketTests   COMMAND test_token_bucket)
add_test(NAME SlidingWindowTests COMMAND test_sliding_window)
add_test(NAME SchedulerTests     COMMAND test_scheduler)

# ─── Install ──────────────────────────────────────────────────────────────────
install(TARGETS rate_limiter_server DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C++ standard: ${CMAKE_CXX_STANDARD}")
