cmake_minimum_required(VERSION 3.25)
project(orderbook VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

#pragma region Options

option(OB_BUILD_TESTS "Build the unit tests"       ON)
option(OB_BUILD_BENCH "Build the micro-benchmarks" ON)
option(OB_BUILD_TOOLS "Build gen_flow and replay"  ON)
option(OB_DIST        "Portable binaries"          OFF)

# Distributed binaries carry their C++ runtime, so they run without a compiler or redistributable installed
if(OB_DIST)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
        set(CMAKE_POLICY_DEFAULT_CMP0091 NEW) # Applies it to the dependencies too.
    else()
        add_link_options(-static-libstdc++ -static-libgcc)
    endif()
endif()

#pragma endregion

#pragma region Dependencies

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# Google Benchmark: no self-tests, no gtest dependency
set(BENCHMARK_ENABLE_TESTING     OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL     OFF CACHE BOOL "" FORCE)
set(BENCHMARK_INSTALL_DOCS       OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_WERROR      OFF CACHE BOOL "" FORCE)

# HdrHistogram: static library only, without the log format, which would need zlib
set(HDR_LOG_REQUIRED              DISABLED CACHE STRING "" FORCE)
set(HDR_HISTOGRAM_BUILD_PROGRAMS  OFF      CACHE BOOL   "" FORCE)
set(HDR_HISTOGRAM_BUILD_SHARED    OFF      CACHE BOOL   "" FORCE)
set(HDR_HISTOGRAM_INSTALL_SHARED  OFF      CACHE BOOL   "" FORCE)
set(HDR_HISTOGRAM_INSTALL_STATIC  OFF      CACHE BOOL   "" FORCE)

set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)

FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON SYSTEM)
FetchContent_Declare(benchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.9.5.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON SYSTEM)
FetchContent_Declare(hdr_histogram
    URL https://github.com/HdrHistogram/HdrHistogram_c/archive/refs/tags/0.12.1.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON SYSTEM)

if(OB_BUILD_TESTS)
    FetchContent_MakeAvailable(doctest)
endif()
if(OB_BUILD_BENCH)
    FetchContent_MakeAvailable(benchmark)
endif()
if(OB_BUILD_TOOLS)
    FetchContent_MakeAvailable(hdr_histogram)
endif()

#pragma endregion

#pragma region Shared settings

# Strict warnings, treated as errors, for every target of the project
add_library(ob_warnings INTERFACE)
if(MSVC)
    target_compile_options(ob_warnings INTERFACE /W4 /WX /permissive-)
else()
    target_compile_options(ob_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror)
endif()

#pragma endregion

#pragma region orderbook library

add_library(orderbook STATIC
    src/book_baseline.cpp
    src/book_fast.cpp
    src/book_reference.cpp
    src/events.cpp
    src/flow_file.cpp
    src/flow_generator.cpp
    src/types.cpp)
target_include_directories(orderbook PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(orderbook PRIVATE ob_warnings)

#pragma endregion

#pragma region Tools

if(OB_BUILD_TOOLS)
    add_executable(gen_flow tools/gen_flow.cpp)
    target_link_libraries(gen_flow PRIVATE orderbook ob_warnings)

    add_executable(replay tools/replay.cpp)
    target_link_libraries(replay PRIVATE orderbook hdr_histogram_static ob_warnings)
endif()

#pragma endregion

#pragma region Tests

if(OB_BUILD_TESTS)
    enable_testing()
    add_executable(ob_tests
        tests/test_main.cpp
        tests/test_differential.cpp
        tests/test_flow.cpp
        tests/test_id_index.cpp
        tests/test_matching.cpp
        tests/test_tick_set.cpp
        tests/test_types.cpp)
    target_link_libraries(ob_tests PRIVATE orderbook doctest::doctest ob_warnings)
    # doctest only forward-declares std::ostream by default: MSVC needs its definition to print a std::string_view
    target_compile_definitions(ob_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)

    # Its own program: it replaces the global operator new, which would slow the other tests down
    add_executable(ob_allocation_tests
        tests/test_main.cpp
        tests/test_allocations.cpp)
    target_link_libraries(ob_allocation_tests PRIVATE orderbook doctest::doctest ob_warnings)
    target_compile_definitions(ob_allocation_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
    add_test(NAME allocations COMMAND ob_allocation_tests)

    # Two entries, so that ctest -j runs the long comparison next to the quick scenarios
    add_test(NAME scenarios    COMMAND ob_tests --test-suite-exclude=differential)
    add_test(NAME differential COMMAND ob_tests --test-suite=differential)

    # The command-line tools, end to end: generate a flow, then replay it
    if(OB_BUILD_TOOLS)
        add_test(NAME gen_flow COMMAND gen_flow test.flow --messages 20000 --resting 500)
        add_test(NAME replay   COMMAND replay test.flow --runs 1 --csv test_latency.csv)
        set_tests_properties(gen_flow PROPERTIES FIXTURES_SETUP flow)
        set_tests_properties(replay   PROPERTIES FIXTURES_REQUIRED flow PASS_REGULAR_EXPRESSION "clock itself")
    endif()
endif()

#pragma endregion

#pragma region Benchmarks

if(OB_BUILD_BENCH)
    add_executable(ob_bench
        bench/bench_book.cpp
        bench/bench_clock.cpp)
    target_link_libraries(ob_bench PRIVATE orderbook benchmark::benchmark_main ob_warnings)
endif()

#pragma endregion

#pragma region Packaging

# cpack --preset dist: an archive with the tools, a quick start and the licenses
if(OB_BUILD_TOOLS)
    install(TARGETS gen_flow replay RUNTIME DESTINATION . COMPONENT orderbook)
    install(FILES packaging/README.txt DESTINATION . COMPONENT orderbook)
    install(FILES LICENSE DESTINATION licenses RENAME orderbook.txt COMPONENT orderbook)
    install(FILES ${hdr_histogram_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME hdr-histogram.txt
            COMPONENT orderbook)

    if(WIN32)
        set(CPACK_GENERATOR ZIP)
        set(packageSystem windows)
    else()
        set(CPACK_GENERATOR TGZ)
        set(packageSystem linux)
    endif()
    set(CPACK_PACKAGE_FILE_NAME "orderbook-${PROJECT_VERSION}-${packageSystem}-x64")
    set(CPACK_COMPONENT_INCLUDE_TOPLEVEL_DIRECTORY ON)
    set(CPACK_STRIP_FILES ON)
    set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
    set(CPACK_COMPONENTS_ALL orderbook)
    set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
    include(CPack)
endif()

#pragma endregion
