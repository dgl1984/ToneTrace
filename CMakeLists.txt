cmake_minimum_required(VERSION 3.25)

# macOS releases are universal and must be configured before project().
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TONETRACE_VERSION
  LIMIT_COUNT 1)
if(NOT TONETRACE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "VERSION must contain one semantic version such as 1.0.0")
endif()
# Incremental developer builds must relabel artefacts when VERSION changes;
# without this dependency CMake keeps the previous version in the plug-in
# metadata until some other CMake input changes.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(ToneTrace
  VERSION ${TONETRACE_VERSION}
  DESCRIPTION "Tone Trace matching engine and shared JUCE plug-in project"
  LANGUAGES CXX)

if(APPLE)
  enable_language(C)
endif()

include(CTest)
include(GNUInstallDirs)

option(TONETRACE_BUILD_TOOLS "Build Tone Trace command-line and evaluation tools" ON)
option(TONETRACE_BUILD_TESTS "Build Tone Trace automated tests" ON)
option(TONETRACE_BUILD_PLUGINS "Build the shared JUCE plug-in implementation" ON)
option(TONETRACE_STATIC_MSVC_RUNTIME
       "Use the static MSVC runtime so portable Windows builds need no redist" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC AND TONETRACE_STATIC_MSVC_RUNTIME)
  set(CMAKE_MSVC_RUNTIME_LIBRARY
      "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

function(tonetrace_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /EHsc)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

add_library(tonetrace_engine STATIC
  src/tonetrace_engine.cpp
  src/tonetrace_realtime.cpp
  src/tonetrace_describe.cpp)
add_library(ToneTrace::Engine ALIAS tonetrace_engine)
target_include_directories(tonetrace_engine
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(tonetrace_engine PUBLIC cxx_std_20)
set_target_properties(tonetrace_engine PROPERTIES
  POSITION_INDEPENDENT_CODE ON)
tonetrace_enable_warnings(tonetrace_engine)

if(TONETRACE_BUILD_TOOLS)
  add_executable(tonetrace-match src/main.cpp)
  target_link_libraries(tonetrace-match PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-match)

  add_executable(tonetrace-fixture-eval tools/fixture_eval.cpp)
  target_link_libraries(tonetrace-fixture-eval PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-fixture-eval)

  add_executable(tonetrace-pair-eval tools/pair_eval.cpp)
  target_link_libraries(tonetrace-pair-eval PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-pair-eval)

  add_executable(tonetrace-stability-eval tools/stability_eval.cpp)
  target_link_libraries(tonetrace-stability-eval PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-stability-eval)

  add_executable(tonetrace-realtime-bench tools/realtime_bench.cpp)
  target_link_libraries(tonetrace-realtime-bench PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-realtime-bench)

  install(TARGETS
      tonetrace-match
      tonetrace-fixture-eval
      tonetrace-pair-eval
      tonetrace-stability-eval
      tonetrace-realtime-bench
    RUNTIME DESTINATION tools COMPONENT Development)
endif()

if(TONETRACE_BUILD_TESTS)
  add_executable(tonetrace-tests tests/test_engine.cpp)
  target_link_libraries(tonetrace-tests PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-tests)
  install(TARGETS tonetrace-tests
    RUNTIME DESTINATION diagnostics COMPONENT Development)
  if(BUILD_TESTING)
    add_test(NAME tonetrace-engine COMMAND tonetrace-tests)
  endif()

  add_executable(tonetrace-realtime-tests tests/test_realtime.cpp)
  target_link_libraries(tonetrace-realtime-tests PRIVATE ToneTrace::Engine)
  tonetrace_enable_warnings(tonetrace-realtime-tests)
  install(TARGETS tonetrace-realtime-tests
    RUNTIME DESTINATION diagnostics COMPONENT Development)
  if(BUILD_TESTING)
    add_test(NAME tonetrace-realtime COMMAND tonetrace-realtime-tests)
  endif()

  add_executable(tonetrace-ui-layout-tests tests/test_ui_layout.cpp)
  target_include_directories(tonetrace-ui-layout-tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_features(tonetrace-ui-layout-tests PRIVATE cxx_std_20)
  tonetrace_enable_warnings(tonetrace-ui-layout-tests)
  install(TARGETS tonetrace-ui-layout-tests
    RUNTIME DESTINATION diagnostics COMPONENT Development)
  if(BUILD_TESTING)
    add_test(NAME tonetrace-ui-layout COMMAND tonetrace-ui-layout-tests)
  endif()

endif()

if(TONETRACE_BUILD_PLUGINS)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/plugins/CMakeLists.txt")
    add_subdirectory(plugins)
  else()
    message(STATUS "No plug-in implementation is present; building engine and tools")
  endif()
endif()

install(FILES
    README.md
    MANUAL.md
    CHANGELOG.md
    RELEASE_NOTES.md
    DESIGN.md
    GUI_DESIGN.md
    RELEASING.md
    CONTRIBUTING.md
    TESTING.md
    SECURITY.md
  DESTINATION docs
  COMPONENT Release)

# The package README links to plugins/README.md; keep that relative path valid
# inside docs/ so the shipped documentation is self-contained.
install(FILES
    plugins/README.md
  DESTINATION docs/plugins
  COMPONENT Release)

install(FILES
    LICENSE
  DESTINATION .
  COMPONENT Release)

# Keep the user documentation self-contained inside the portable package.
install(FILES LICENSE DESTINATION docs COMPONENT Release)

