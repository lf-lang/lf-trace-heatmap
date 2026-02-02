/**
 * @file heatmap_trace.h
 * @brief Internal definitions for the heatmap trace plugin.
 *
 * This plugin streams reaction execution statistics over TCP as
 * newline-delimited JSON for live heat map visualization.
 */
#ifndef HEATMAP_TRACE_H
#define HEATMAP_TRACE_H

#include "trace.h"

/** Maximum number of registered trace objects (reactors, triggers, etc.). */
#define HEATMAP_MAX_OBJECTS 1024

/** Maximum number of distinct (reactor, reaction_index) pairs tracked. */
#define HEATMAP_MAX_REACTIONS 1024

/** Default TCP port for the heatmap server. Overridden by LF_HEATMAP_PORT. */
#define HEATMAP_DEFAULT_PORT 15045

/** Flush interval in nanoseconds (~100 ms). */
#define HEATMAP_FLUSH_INTERVAL_NS (100LL * 1000000LL)

/** Size of the JSON send buffer. */
#define HEATMAP_SEND_BUF_SIZE 16384

/**
 * @brief Per-reaction aggregated statistics.
 *
 * Keyed by (pointer, reaction_index) where pointer identifies the reactor
 * and reaction_index is the dst_id from the trace record.
 */
typedef struct {
    void* pointer;            /**< Reactor self-struct pointer (hash key). */
    int reaction_index;       /**< Reaction number / dst_id (hash key). */
    int occupied;             /**< Non-zero if this slot is in use. */
    char reactor_desc[256];   /**< Cached reactor description string. */
    int64_t sum_ns;           /**< Sum of execution durations (nanoseconds). */
    int64_t max_ns;           /**< Maximum execution duration (nanoseconds). */
    int64_t count;            /**< Number of completed reaction executions. */
} reaction_stats_t;

#endif // HEATMAP_TRACE_H
