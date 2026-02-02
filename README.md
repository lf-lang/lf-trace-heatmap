# lf-trace-heatmap

A Lingua Franca C trace plugin that streams reaction execution times over TCP
for live heat map visualization.

## Overview

This plugin implements the `lf_tracing_*` API from
[reactor-c](https://github.com/lf-lang/reactor-c) and sends newline-delimited
JSON messages over a TCP socket. A language server or other visualization tool
connects as the TCP server and receives per-reaction execution statistics in
real time.

## Protocol

The plugin connects to `127.0.0.1:<port>` where `<port>` is configured via the
`LF_HEATMAP_PORT` environment variable (default: `15045`).

Messages are newline-delimited JSON:

### Registration (sent at startup)
```json
{"type":"register","object":{"id":0,"description":"MyReactor","obj_type":"reactor"}}
```

### Execution data (sent periodically, ~100ms)
```json
{"type":"execution_data","reactions":[{"reactor":"MyReactor","index":0,"avg_ns":1500,"max_ns":3200,"count":42}]}
```

### Shutdown
```json
{"type":"shutdown"}
```

## Building

### Standalone build

```bash
mkdir build && cd build
cmake .. -DLOG_LEVEL=2
make
```

This produces `lib/liblf-trace-impl.a`.

### Usage in a Lingua Franca program

```lf
target C {
    cmake-include: ["path/to/lf-trace-heatmap/plugin.cmake"]
};
```

Build the plugin first, then set `LF_TRACE_PLUGIN_INSTALL` to the install
directory before building the LF program.

## Environment Variables

| Variable | Default | Description |
|---|---|---|
| `LF_HEATMAP_PORT` | `15045` | TCP port to connect to |
