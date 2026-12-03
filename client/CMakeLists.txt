# Skowork desktop client (add-client-foundation design D2a, D9, D10).
#
# Windows: GCC on MinGW-w64 builds everything. Other platforms (local sanitizer and fuzz builds on Linux; unit tests
# and parser fuzzing run locally, client/build-pipeline) build only the portable libraries and their tests.
cmake_minimum_required(VERSION 3.25)
project(skowork_client VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SKOWORK_TESTS "Build unit tests" ON)
option(SKOWORK_DEV_ENDPOINTS "Accept http:// loopback endpoints (debug and test builds only, design D10)" OFF)
option(SKOWORK_SANITIZE "Build with -fsanitize=address,undefined (local Linux builds only)" OFF)
option(SKOWORK_FUZZ "Build fuzz targets (AFL++ or libFuzzer-compatible entry points)" OFF)
set(SKOWORK_CHANNEL "dev" CACHE STRING "Build channel reported in About and at registration")
set(SKOWORK_COMMIT "unknown" CACHE STRING "Commit identifier reported in About and at registration")
set(SKOWORK_VERSION "${PROJECT_VERSION}" CACHE STRING "Product version")

set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
include(cmake/Flags.cmake)

# --- third-party ----------------------------------------------------------------------------------------
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json SYSTEM INTERFACE ${TP}/nlohmann_json)
target_compile_definitions(nlohmann_json INTERFACE JSON_USE_IMPLICIT_CONVERSIONS=0)

# Document Text Extraction (add-core-tools-and-mcp design D4): the zip container and the OOXML parts.
add_library(miniz STATIC ${TP}/miniz/miniz.c)
target_include_directories(miniz SYSTEM PUBLIC ${TP}/miniz)
target_compile_definitions(miniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_compile_options(miniz PRIVATE -w)
add_library(pugixml STATIC ${TP}/pugixml/pugixml.cpp)
target_include_directories(pugixml SYSTEM PUBLIC ${TP}/pugixml)
target_compile_options(pugixml PRIVATE -w)
# Markdown of model output (add-native-ui design D4).
add_library(md4c STATIC ${TP}/md4c/md4c.c)
target_include_directories(md4c SYSTEM PUBLIC ${TP}/md4c)
target_compile_options(md4c PRIVATE -w)

# --- portable libraries ---------------------------------------------------------------------------------
add_subdirectory(src/base)
add_subdirectory(src/contract)
add_subdirectory(src/policy)
add_subdirectory(src/extract)
add_subdirectory(src/tools)
add_subdirectory(src/telemetry)
add_subdirectory(src/mcp)
add_subdirectory(src/browser)
add_subdirectory(src/computer)  # the Windows part is guarded inside
add_subdirectory(src/skills)  # likewise
add_subdirectory(src/ui)  # the Windows part is guarded inside
add_subdirectory(src/shell)  # likewise
add_subdirectory(src/mail)  # likewise
add_subdirectory(src/knowledge)  # likewise
add_subdirectory(src/meeting)  # likewise
add_subdirectory(src/teams)
add_subdirectory(src/report)
add_subdirectory(src/triage)
add_subdirectory(src/agenda)  # the Windows part is guarded inside

if(WIN32)
  if(NOT MINGW OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "The Windows client is built with GCC on MinGW-w64 (design D2a).")
  endif()
  # Some MinGW GCC builds inject a default Windows manifest even when a target supplies its own.
  # Preserve the compiler's other end files and remove only the known injection for those targets.
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs RESULT_VARIABLE _spec_result OUTPUT_VARIABLE _gcc_specs)
  if(NOT _spec_result EQUAL 0)
    message(FATAL_ERROR "Cannot inspect GCC specs for the Windows manifest configuration")
  endif()
  string(REPLACE "\r\n" "\n" _gcc_specs "${_gcc_specs}")
  string(REGEX MATCH "\\*endfile:\n([^\n]+)" _endfile_match "${_gcc_specs}")
  if(NOT _endfile_match)
    message(FATAL_ERROR "Cannot find GCC endfile specs for the Windows manifest configuration")
  endif()
  set(_endfile "${CMAKE_MATCH_1}")
  set(_default_manifest "%{!shared:%:if-exists(default-manifest.o%s)}")
  string(FIND "${_endfile}" "default-manifest.o" _default_at)
  string(FIND "${_endfile}" "${_default_manifest}" _known_default_at)
  if(NOT _default_at EQUAL -1)
    if(_known_default_at EQUAL -1)
      message(FATAL_ERROR "Unrecognized GCC default manifest injection; inspect the toolchain before linking")
    endif()
    string(REPLACE "${_default_manifest}" "" _endfile "${_endfile}")
    set(_manifest_specs "${CMAKE_BINARY_DIR}/without-default-manifest.specs")
    file(WRITE "${_manifest_specs}" "*endfile:\n${_endfile}\n")
    set(SKOWORK_MANIFEST_LINK_OPTION "-specs=${_manifest_specs}")
  endif()
  include(cmake/Sqlite.cmake)
  add_subdirectory(src/platform)
  add_subdirectory(src/storage)
  add_subdirectory(src/eval)
  add_subdirectory(src/identity)
  add_subdirectory(src/channel)
  add_subdirectory(src/model)
  add_subdirectory(src/runtime)
  add_subdirectory(src/scheduler)
  add_subdirectory(src/sandbox)
  add_subdirectory(src/apps)
  add_subdirectory(src/api_connectors)
  add_subdirectory(src/messaging)
  add_subdirectory(src/host)
  add_subdirectory(src/inbox)
  add_subdirectory(src/app)
  add_subdirectory(src/worker)
endif()

if(SKOWORK_TESTS)
  enable_testing()
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
  set(gtest_disable_pthreads OFF CACHE BOOL "" FORCE)
  add_subdirectory(${TP}/googletest ${CMAKE_BINARY_DIR}/googletest EXCLUDE_FROM_ALL)
  add_subdirectory(tests)
endif()

if(SKOWORK_FUZZ)
  add_subdirectory(fuzz)
endif()
