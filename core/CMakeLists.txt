cmake_minimum_required(VERSION 3.20)
project(ashlar_core LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  # CMake's default /EHsc would fight /EHs-c-; each target says what it needs.
  string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  # The flags Unreal builds modules with: no exceptions, no RTTI, shadowing as errors.
  set(ASHLAR_STRICT_FLAGS /W4 /WX /we4456 /we4457 /we4458 /we4459 /permissive- /utf-8
      /Zc:__cplusplus /EHs-c- /GR- /D_HAS_EXCEPTIONS=0)
else()
  set(ASHLAR_STRICT_FLAGS -Wall -Wextra -Wshadow -Werror -fno-exceptions -fno-rtti)
endif()

file(GLOB ASHLAR_CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp)
list(REMOVE_ITEM ASHLAR_CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/regex_std.cpp)
add_library(ashlar_core STATIC ${ASHLAR_CORE_SOURCES})
target_include_directories(ashlar_core PUBLIC include PRIVATE src)
target_compile_options(ashlar_core PRIVATE ${ASHLAR_STRICT_FLAGS})

# Every public header compiles on its own (one translation unit each).
file(GLOB ASHLAR_PUBLIC_HEADERS CONFIGURE_DEPENDS include/ashlar/*.h)
set(ASHLAR_HEADER_CHECKS "")
foreach(header ${ASHLAR_PUBLIC_HEADERS})
  get_filename_component(name "${header}" NAME_WE)
  set(tu "${CMAKE_CURRENT_BINARY_DIR}/header_check/${name}.cpp")
  file(WRITE "${tu}.in" "#include <ashlar/${name}.h>\n")
  configure_file("${tu}.in" "${tu}" COPYONLY)
  list(APPEND ASHLAR_HEADER_CHECKS "${tu}")
endforeach()
add_library(ashlar_header_check OBJECT ${ASHLAR_HEADER_CHECKS})
target_include_directories(ashlar_header_check PRIVATE include)
target_compile_options(ashlar_header_check PRIVATE ${ASHLAR_STRICT_FLAGS})

# The default `pattern` engine wraps std::regex, which reports bad patterns by throwing, so it
# lives in its own library built with exceptions. Hosts with their own engine skip it.
add_library(ashlar_regex_std STATIC src/regex_std.cpp)
target_include_directories(ashlar_regex_std PUBLIC include)
if(MSVC)
  target_compile_options(ashlar_regex_std PRIVATE /W4 /WX /permissive- /utf-8 /EHsc)
endif()

function(ashlar_tool name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE ashlar_core ashlar_regex_std)
  target_include_directories(${name} PRIVATE tools)
  target_compile_options(${name} PRIVATE ${ASHLAR_STRICT_FLAGS})
  get_filename_component(ASHLAR_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
  target_compile_definitions(${name} PRIVATE ASHLAR_REPO_ROOT="${ASHLAR_REPO_ROOT}" _CRT_SECURE_NO_WARNINGS)
endfunction()

ashlar_tool(ashlar-conformance tools/conformance.cpp tools/interactions.cpp tools/fixture_support.cpp)
ashlar_tool(ashlar-diff tools/diff.cpp tools/fixture_support.cpp)
ashlar_tool(ashlar-bench tools/bench.cpp tools/fixture_support.cpp)
ashlar_tool(ashlar-prompts tools/prompts.cpp tools/fixture_support.cpp)
ashlar_tool(ashlar-unit-tests tests/unit_tests.cpp)
target_include_directories(ashlar-unit-tests PRIVATE src)

enable_testing()
add_test(NAME unit COMMAND ashlar-unit-tests)
add_test(NAME conformance COMMAND ashlar-conformance)
add_test(NAME differential-sample COMMAND ashlar-diff)
# System prompts, cloud config blocks and authored specs, byte for byte against lang-core.
add_test(NAME prompts COMMAND ashlar-prompts)
# The smoke corpus holds one deliberately wrong record: its final and batch summaries must mismatch.
add_test(NAME differential-smoke COMMAND ashlar-diff --corpus ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/diff-smoke.jsonl
         --out ${CMAKE_CURRENT_BINARY_DIR}/diff-smoke.json --expect 2)
