/**
 * @file heatmap_trace.c
 * @brief Heatmap trace plugin implementation.
 *
 * Implements the reactor-c trace API (lf_tracing_*) by streaming reaction
 * execution statistics over a TCP socket as newline-delimited JSON.
 *
 * Protocol messages:
 *   {"type":"register","object":{"id":<n>,"description":"<name>","obj_type":"<type>"}}\n
 *   {"type":"execution_data","reactions":[...]}\n
 *   {"type":"shutdown"}\n
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>

#include "trace.h"
#include "trace_types.h"
#include "platform.h"
#include "heatmap_trace.h"

// ---------------------------------------------------------------------------
// Version
// ---------------------------------------------------------------------------

static version_t version = {
    .build_config = {
        .single_threaded = TRIBOOL_DOES_NOT_MATTER,
#ifdef NDEBUG
        .build_type_is_debug = TRIBOOL_FALSE,
#else
        .build_type_is_debug = TRIBOOL_TRUE,
#endif
        .log_level = LOG_LEVEL,
    },
    .core_version_name = NULL,
};

const version_t* lf_version_tracing() { return &version; }

// ---------------------------------------------------------------------------
// Private state
// ---------------------------------------------------------------------------

/** Platform mutex protecting shared state. */
static lf_platform_mutex_ptr_t hm_mutex;

/** TCP socket file descriptor (-1 when not connected). */
static int hm_sockfd = -1;

/** Whether the plugin is active (socket connected). */
static int hm_enabled = 0;

/** Object description table (mirrors the xronos approach). */
static object_description_t hm_objects[HEATMAP_MAX_OBJECTS];
static size_t hm_objects_size = 0;

/** Per-reaction statistics hash map (open addressing). */
static reaction_stats_t hm_stats[HEATMAP_MAX_REACTIONS];

/** Physical time of the last flush (nanoseconds). */
static int64_t hm_last_flush_time = 0;

/** Start time provided by the runtime. */
static int64_t hm_start_time = 0;

// Thread-local storage for tracking in-flight reactions.
// In the LF runtime, a worker thread runs exactly one reaction at a time:
// reaction_starts is always followed by reaction_ends before the next start.
#if __STDC_VERSION__ >= 201112L
#define LF_THREAD_LOCAL _Thread_local
#else
#define LF_THREAD_LOCAL __thread
#endif

static LF_THREAD_LOCAL void*   tl_active_pointer = NULL;
static LF_THREAD_LOCAL int     tl_active_dst_id = -1;
static LF_THREAD_LOCAL int64_t tl_active_start_time = 0;

// ---------------------------------------------------------------------------
// TCP helpers
// ---------------------------------------------------------------------------

/**
 * @brief Connect a TCP socket to 127.0.0.1:port.
 * @return socket fd on success, -1 on failure.
 */
static int tcp_connect(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }

    // Disable Nagle for lower latency on small JSON messages.
    int flag = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

/**
 * @brief Send a complete buffer over TCP. Handles partial writes.
 * @return 0 on success, -1 on failure (disables plugin).
 */
static int tcp_send(const char* buf, size_t len) {
    if (!hm_enabled || hm_sockfd < 0) {
        return -1;
    }
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(hm_sockfd, buf + sent, len - sent);
        if (n <= 0) {
            // Connection lost — disable tracing silently.
            hm_enabled = 0;
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Hash map helpers
// ---------------------------------------------------------------------------

/**
 * @brief Hash function for (pointer, reaction_index) -> table index.
 */
static size_t stats_hash(void* pointer, int reaction_index) {
    uintptr_t h = (uintptr_t)pointer;
    h = (h ^ (h >> 16)) * 2654435761u;
    h ^= (unsigned int)reaction_index * 40343u;
    return (size_t)(h % HEATMAP_MAX_REACTIONS);
}

/**
 * @brief Look up or insert a reaction_stats_t entry.
 * @param desc Reactor description string (copied on first insert).
 * @return Pointer to the entry, or NULL if the table is full.
 */
static reaction_stats_t* stats_get_or_insert(void* pointer, int reaction_index,
                                              const char* desc) {
    size_t idx = stats_hash(pointer, reaction_index);
    for (size_t i = 0; i < HEATMAP_MAX_REACTIONS; i++) {
        size_t probe = (idx + i) % HEATMAP_MAX_REACTIONS;
        reaction_stats_t* entry = &hm_stats[probe];
        if (!entry->occupied) {
            // Insert new entry.
            entry->pointer = pointer;
            entry->reaction_index = reaction_index;
            entry->occupied = 1;
            entry->sum_ns = 0;
            entry->max_ns = 0;
            entry->count = 0;
            if (desc) {
                strncpy(entry->reactor_desc, desc, sizeof(entry->reactor_desc) - 1);
                entry->reactor_desc[sizeof(entry->reactor_desc) - 1] = '\0';
            } else {
                snprintf(entry->reactor_desc, sizeof(entry->reactor_desc), "unknown_%p", pointer);
            }
            return entry;
        }
        if (entry->pointer == pointer && entry->reaction_index == reaction_index) {
            return entry;
        }
    }
    return NULL; // Table full.
}

// ---------------------------------------------------------------------------
// Object table helpers
// ---------------------------------------------------------------------------

/**
 * @brief Find an object description by pointer.
 */
static object_description_t* find_object(void* pointer) {
    if (!pointer) return NULL;
    for (size_t i = 0; i < hm_objects_size; i++) {
        if (hm_objects[i].pointer == pointer) {
            return &hm_objects[i];
        }
    }
    return NULL;
}

/**
 * @brief Return string name for an _lf_trace_object_t enum.
 */
static const char* obj_type_str(_lf_trace_object_t t) {
    switch (t) {
        case trace_reactor: return "reactor";
        case trace_trigger: return "trigger";
        case trace_user:    return "user";
        default:            return "unknown";
    }
}

// ---------------------------------------------------------------------------
// Flush logic
// ---------------------------------------------------------------------------

/**
 * @brief Flush aggregated reaction stats to the TCP server.
 *
 * Builds a single JSON message containing all reactions with count > 0,
 * sends it, and resets the counters. Must be called with hm_mutex held.
 */
static void flush_stats(void) {
    if (!hm_enabled) return;

    // Build JSON payload into a stack buffer.
    char buf[HEATMAP_SEND_BUF_SIZE];
    int pos = 0;
    int first = 1;

    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos,
                    "{\"type\":\"execution_data\",\"reactions\":[");

    for (size_t i = 0; i < HEATMAP_MAX_REACTIONS; i++) {
        reaction_stats_t* e = &hm_stats[i];
        if (!e->occupied || e->count == 0) continue;

        int64_t avg_ns = e->sum_ns / e->count;

        if ((size_t)pos > sizeof(buf) - 256) {
            // Safety: truncate rather than overflow.
            break;
        }

        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos,
                        "%s{\"reactor\":\"%s\",\"index\":%d,"
                        "\"avg_ns\":%lld,\"max_ns\":%lld,\"count\":%lld}",
                        first ? "" : ",",
                        e->reactor_desc,
                        e->reaction_index,
                        (long long)avg_ns,
                        (long long)e->max_ns,
                        (long long)e->count);
        first = 0;

        // Reset counters for next interval.
        e->sum_ns = 0;
        e->max_ns = 0;
        e->count = 0;
    }

    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "]}\n");

    // Only send if there was at least one reaction.
    if (!first) {
        tcp_send(buf, (size_t)pos);
    }
}

// ---------------------------------------------------------------------------
// Trace API implementation
// ---------------------------------------------------------------------------

void lf_tracing_global_init(char* process_name, char* process_names,
                            int process_id, int max_num_local_threads) {
    (void)process_name;
    (void)process_names;
    (void)process_id;
    (void)max_num_local_threads;

    hm_mutex = lf_platform_mutex_new();
    if (!hm_mutex) {
        fprintf(stderr, "WARNING: lf-trace-heatmap: failed to create mutex.\n");
        return;
    }

    memset(hm_objects, 0, sizeof(hm_objects));
    hm_objects_size = 0;
    memset(hm_stats, 0, sizeof(hm_stats));
    hm_last_flush_time = 0;

    // Determine TCP port from environment.
    int port = HEATMAP_DEFAULT_PORT;
    const char* port_env = getenv("LF_HEATMAP_PORT");
    if (port_env) {
        int p = atoi(port_env);
        if (p > 0 && p <= 65535) {
            port = p;
        }
    }

    hm_sockfd = tcp_connect(port);
    if (hm_sockfd < 0) {
        fprintf(stderr,
                "WARNING: lf-trace-heatmap: could not connect to 127.0.0.1:%d "
                "(tracing disabled).\n", port);
        hm_enabled = 0;
        return;
    }

    hm_enabled = 1;
    fprintf(stderr, "INFO: lf-trace-heatmap: connected to 127.0.0.1:%d\n", port);
}

void lf_tracing_set_start_time(int64_t start_time) {
    hm_start_time = start_time;
}

void lf_tracing_register_trace_event(object_description_t description) {
    lf_platform_mutex_lock(hm_mutex);

    // Store in local table.
    size_t id = hm_objects_size;
    if (hm_objects_size < HEATMAP_MAX_OBJECTS) {
        hm_objects[hm_objects_size] = description;
        hm_objects_size++;
    }

    // Send registration JSON to server.
    if (hm_enabled) {
        char buf[512];
        const char* desc = description.description ? description.description : "";
        const char* otype = obj_type_str(description.type);
        int n = snprintf(buf, sizeof(buf),
                         "{\"type\":\"register\",\"object\":"
                         "{\"id\":%zu,\"description\":\"%s\",\"obj_type\":\"%s\"}}\n",
                         id, desc, otype);
        if (n > 0 && (size_t)n < sizeof(buf)) {
            tcp_send(buf, (size_t)n);
        }
    }

    lf_platform_mutex_unlock(hm_mutex);
}

void lf_tracing_tracepoint(int worker, trace_record_nodeps_t* tr) {
    (void)worker;
    if (!tr) return;
    if (!hm_enabled) return;

    // We only care about reaction start/end events.
    if (tr->event_type == reaction_starts) {
        // Record start time in thread-local storage. No lock needed.
        tl_active_pointer = tr->pointer;
        tl_active_dst_id = tr->dst_id;
        tl_active_start_time = tr->physical_time;
        return;
    }

    if (tr->event_type == reaction_ends) {
        // Compute duration from the matching reaction_starts.
        if (!tl_active_pointer) return;

        int64_t duration_ns = tr->physical_time - tl_active_start_time;
        if (duration_ns < 0) duration_ns = 0;

        void* pointer = tl_active_pointer;
        int dst_id = tl_active_dst_id;

        // Clear thread-local state.
        tl_active_pointer = NULL;
        tl_active_dst_id = -1;
        tl_active_start_time = 0;

        // Update aggregated stats under lock.
        lf_platform_mutex_lock(hm_mutex);

        // Look up reactor description.
        object_description_t* obj = find_object(pointer);
        const char* desc = (obj && obj->description) ? obj->description : NULL;

        reaction_stats_t* entry = stats_get_or_insert(pointer, dst_id, desc);
        if (entry) {
            entry->sum_ns += duration_ns;
            if (duration_ns > entry->max_ns) {
                entry->max_ns = duration_ns;
            }
            entry->count++;
        }

        // Check if it is time to flush.
        if (hm_last_flush_time == 0) {
            hm_last_flush_time = tr->physical_time;
        } else if (tr->physical_time - hm_last_flush_time >= HEATMAP_FLUSH_INTERVAL_NS) {
            flush_stats();
            hm_last_flush_time = tr->physical_time;
        }

        lf_platform_mutex_unlock(hm_mutex);
    }

    // All other event types are silently ignored.
}

void lf_tracing_global_shutdown() {
    if (hm_mutex) {
        lf_platform_mutex_lock(hm_mutex);
    }

    // Final flush of remaining stats.
    if (hm_enabled) {
        flush_stats();

        // Send shutdown message.
        const char* msg = "{\"type\":\"shutdown\"}\n";
        tcp_send(msg, strlen(msg));
    }

    // Close socket.
    if (hm_sockfd >= 0) {
        close(hm_sockfd);
        hm_sockfd = -1;
    }
    hm_enabled = 0;

    if (hm_mutex) {
        lf_platform_mutex_unlock(hm_mutex);
        lf_platform_mutex_free(hm_mutex);
        hm_mutex = NULL;
    }
}
