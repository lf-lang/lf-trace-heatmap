## This CMakeLists is for building an LF trace plugin for TCP heatmap streaming.

# Ensure this is being built standalone
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_LIST_DIR)
    message(FATAL_ERROR "This CMakeLists.txt must be built standalone. It cannot be included from another build.")
endif()

cmake_minimum_required(VERSION 3.13)
project(lf_trace_impl LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Local LF API targets (standalone build)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/lf-api/version)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/lf-api/trace)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/lf-api/platform)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/lf-api/logging)

add_library(lf-trace-impl STATIC)
add_library(lf::trace-impl ALIAS lf-trace-impl)

target_include_directories(lf-trace-impl PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/lf-api/trace
  ${CMAKE_CURRENT_LIST_DIR}/lf-api/trace/types
  ${CMAKE_CURRENT_LIST_DIR}/lf-api/platform
  ${CMAKE_CURRENT_LIST_DIR}/lf-api/logging
  ${CMAKE_CURRENT_LIST_DIR}/lf-api/version
)

target_sources(lf-trace-impl PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/heatmap_trace.c
)

target_include_directories(lf-trace-impl PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# handle compile-time parameters
if(NOT DEFINED LOG_LEVEL)
    set(LOG_LEVEL 2)  # Default: LOG_LEVEL_INFO
    message(STATUS "LOG_LEVEL not set, defaulting to ${LOG_LEVEL} (INFO)")
endif()
target_compile_definitions(lf-trace-impl PRIVATE LOG_LEVEL=${LOG_LEVEL})

# make name platform-independent
set_target_properties(lf-trace-impl PROPERTIES PREFIX "")
# NOTE: the output filename MUST be prefixed with `lib`, otherwise `find_library` cannot find it.
set_target_properties(lf-trace-impl PROPERTIES OUTPUT_NAME "liblf-trace-impl")
set_target_properties(lf-trace-impl PROPERTIES SUFFIX ".a")
set_target_properties(lf-trace-impl PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/lib")
set_target_properties(lf-trace-impl PROPERTIES ARCHIVE_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_LIST_DIR}/lib")
set_target_properties(lf-trace-impl PROPERTIES ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_LIST_DIR}/lib")

# -----------------------------------------------------------------------------
# Install + find_package() support
# -----------------------------------------------------------------------------
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS lf-trace-impl
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/include/"
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

configure_package_config_file(
  "${CMAKE_CURRENT_LIST_DIR}/cmake/lf-trace-heatmapConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/lf-trace-heatmapConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/lf-trace-heatmap"
)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/lf-trace-heatmapConfigVersion.cmake"
  VERSION "0.1.0"
  COMPATIBILITY SameMajorVersion
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/lf-trace-heatmapConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/lf-trace-heatmapConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/lf-trace-heatmap"
)
