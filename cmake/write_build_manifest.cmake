if(NOT DEFINED ROOT OR NOT IS_DIRECTORY "${ROOT}")
  message(FATAL_ERROR "ROOT must name the staged package directory")
endif()
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}")
  message(FATAL_ERROR "SOURCE_ROOT must name the authoritative source directory")
endif()
if(NOT DEFINED OUT)
  message(FATAL_ERROR "OUT must name the manifest file")
endif()
if(NOT DEFINED PLATFORM_NAME)
  set(PLATFORM_NAME "unknown")
endif()
if(NOT DEFINED PROJECT_VERSION)
  message(FATAL_ERROR "PROJECT_VERSION must name the Tone Trace version")
endif()

set(REVISION "source archive")
set(TREE_STATE "unknown")
if(EXISTS "${SOURCE_ROOT}/.git")
  find_package(Git REQUIRED)
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${SOURCE_ROOT}" OUTPUT_VARIABLE REVISION
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=normal
    WORKING_DIRECTORY "${SOURCE_ROOT}" OUTPUT_VARIABLE CHANGES
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  if(CHANGES STREQUAL "")
    set(TREE_STATE "clean")
  else()
    set(TREE_STATE "modified")
  endif()
endif()

string(TIMESTAMP CREATED_UTC "%Y-%m-%dT%H:%M:%SZ" UTC)
file(WRITE "${OUT}"
  "Tone Trace build manifest\n"
  "Created UTC: ${CREATED_UTC}\n"
  "Platform: ${PLATFORM_NAME}\n"
  "Project version: ${PROJECT_VERSION}\n"
  "Git revision: ${REVISION}\n"
  "Working tree: ${TREE_STATE}\n"
  "Build type: Release\n\n"
  "Packaged files\n")

file(GLOB_RECURSE ARTIFACT_FILES LIST_DIRECTORIES false "${ROOT}/*")
file(RELATIVE_PATH MANIFEST_RELATIVE "${ROOT}" "${OUT}")
string(REPLACE "\\" "/" MANIFEST_RELATIVE "${MANIFEST_RELATIVE}")
list(SORT ARTIFACT_FILES)
foreach(FILE_PATH IN LISTS ARTIFACT_FILES)
  file(RELATIVE_PATH RELATIVE_PATH "${ROOT}" "${FILE_PATH}")
  string(REPLACE "\\" "/" RELATIVE_PATH "${RELATIVE_PATH}")
  if(RELATIVE_PATH STREQUAL MANIFEST_RELATIVE)
    continue()
  endif()
  file(SHA256 "${FILE_PATH}" FILE_HASH)
  file(SIZE "${FILE_PATH}" FILE_SIZE)
  file(APPEND "${OUT}" "${FILE_HASH}  ${FILE_SIZE}  ${RELATIVE_PATH}\n")
endforeach()

file(APPEND "${OUT}" "\nAuthoritative source files\n")
include("${CMAKE_CURRENT_LIST_DIR}/source_inventory.cmake")
foreach(ENTRY IN LISTS SOURCE_ENTRIES)
  file(APPEND "${OUT}" "${ENTRY}\n")
endforeach()
