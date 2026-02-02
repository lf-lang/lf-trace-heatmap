/**
 * @file logging_macros.h
 * @brief Logging macros for the logging API.
 * @ingroup Internal
 */
#ifndef LOGGING_MACROS_H
#define LOGGING_MACROS_H
#include "logging.h"
#include <stdbool.h>

#ifndef LOG_LEVEL
#define LOG_LEVEL LOG_LEVEL_INFO
#endif

static const bool _lf_log_level_is_log = LOG_LEVEL >= LOG_LEVEL_LOG;
static const bool _lf_log_level_is_debug = LOG_LEVEL >= LOG_LEVEL_DEBUG;

#define LF_PRINT_LOG(format, ...)                                                                                      \
  do {                                                                                                                 \
    if (_lf_log_level_is_log) {                                                                                        \
      lf_print_log(format, ##__VA_ARGS__);                                                                             \
    }                                                                                                                  \
  } while (0)

#define LF_PRINT_DEBUG(format, ...)                                                                                    \
  do {                                                                                                                 \
    if (_lf_log_level_is_debug) {                                                                                      \
      lf_print_debug(format, ##__VA_ARGS__);                                                                           \
    }                                                                                                                  \
  } while (0)

#endif // LOGGING_MACROS_H
