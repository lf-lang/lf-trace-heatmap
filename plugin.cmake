# CMake include file for lf-trace-heatmap plugin
# This file should be used with the cmake-include target property in Lingua Franca.
#
# Usage in .lf file:
#   target C {
#       cmake-include: ["relative/or/absolute/path/to/plugin.cmake"]
#   };
#
# Build the plugin once to create the library:
#   mkdir build && cd build && cmake .. -DLOG_LEVEL=2 && make
#   (or cmake --install . --prefix ../install)
#
# Then, for any LF program build, point to the install directory:
#   cmake ... -DLF_TRACE_PLUGIN_INSTALL=/abs/path/to/install
# Or set an environment variable:
#   export LF_TRACE_PLUGIN_INSTALL=/abs/path/to/install
# Or place plugin.cmake next to the install directory and it will auto-detect

if(NOT DEFINED LF_TRACE_PLUGIN_INSTALL)
  if(DEFINED ENV{LF_TRACE_PLUGIN_INSTALL})
    set(LF_TRACE_PLUGIN_INSTALL "$ENV{LF_TRACE_PLUGIN_INSTALL}")
  elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/install")
    set(LF_TRACE_PLUGIN_INSTALL "${CMAKE_CURRENT_SOURCE_DIR}/install")
  elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/install")
    get_filename_component(PLUGIN_DIR "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
    set(LF_TRACE_PLUGIN_INSTALL "${PLUGIN_DIR}/install")
  elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/lib/liblf-trace-impl.a")
    # Auto-detect: plugin.cmake lives next to the lib/ directory (dev build).
    get_filename_component(PLUGIN_DIR "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
    set(LF_TRACE_PLUGIN_INSTALL "${PLUGIN_DIR}")
  else()
    message(FATAL_ERROR
      "LF_TRACE_PLUGIN_INSTALL is not set.\n"
      "Build the plugin first (mkdir build && cd build && cmake .. && make),\n"
      "then set LF_TRACE_PLUGIN_INSTALL (CMake -D or environment variable) to the absolute path of the install directory.")
  endif()
endif()

get_filename_component(LF_TRACE_PLUGIN_INSTALL "${LF_TRACE_PLUGIN_INSTALL}" ABSOLUTE)
set(LF_TRACE_LIB_DIR "${LF_TRACE_PLUGIN_INSTALL}/lib")
set(LF_TRACE_INC_DIR "${LF_TRACE_PLUGIN_INSTALL}/include")

if(NOT EXISTS "${LF_TRACE_LIB_DIR}/liblf-trace-impl.a")
  message(FATAL_ERROR "Expected ${LF_TRACE_LIB_DIR}/liblf-trace-impl.a. Did you build the plugin?")
endif()

if(NOT EXISTS "${LF_TRACE_INC_DIR}")
  message(WARNING "Expected ${LF_TRACE_INC_DIR} to exist (headers).")
endif()

message(STATUS "lf-trace-heatmap install: ${LF_TRACE_PLUGIN_INSTALL}")
message(STATUS "  include: ${LF_TRACE_INC_DIR}")
message(STATUS "  lib:     ${LF_TRACE_LIB_DIR}")

target_include_directories(${LF_MAIN_TARGET} PRIVATE "${LF_TRACE_INC_DIR}")

target_link_libraries(${LF_MAIN_TARGET} PRIVATE "${LF_TRACE_LIB_DIR}/liblf-trace-impl.a")

# Link pthread (required for LF runtime)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(${LF_MAIN_TARGET} PRIVATE Threads::Threads)
endif()

message(STATUS "lf-trace-heatmap plugin configured for target: ${LF_MAIN_TARGET}")
