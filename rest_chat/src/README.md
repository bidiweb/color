# `rest_chat` Libraries (`src/`)

The transport-agnostic `rest_chat` core, failover JSON serializer, and the two real-HTTP transport
libraries built on top of them (all in `namespace color::rest_chat`). These are libraries only —
runnable client/server executables live in [`demo/`](../demo/README.md).

```text
src/core/     rest_chat_core         — transport-agnostic protocol core (Client, Server)
src/wire/     rest_chat_wire         — JSON serialization for failover checkpoint & replay
src/client/   rest_chat_http_client  — libcurl client transport (CurlTransport, HttpClient)
src/server/   rest_chat_interceptor  — google/net_http RequestInterceptor (Interceptor)
```

## Design Notes

- **Transport-agnostic core (`src/core/`):** `Client` and `Server` contain all protocol state
  machines with zero networking dependencies, so the same code runs over both the simulated
  verification network and real HTTP transports.
- **Client transport (`src/client/`):** `CurlTransport` is a thin C++ wrapper over `libcurl` whose
  sole added behavior is client-side failure injection (randomly dropping outgoing requests or
  incoming responses). Retries happen at the transport layer in `HttpClient` outside the protocol
  core.
- **Server interceptor (`src/server/`):** `Interceptor` integrates with the multi-threaded
  [`google/net_http`](https://github.com/google/net_http) `RequestInterceptor` API as a reusable
  framework library. `rest_chat` is transparent to request/response application logic, exposing the
  committed total-ordered request/response history as the conversation state. Verification and demo
  setups rely on client-side failure injection only.

## What Builds When

The core and wire libraries always build. Each HTTP transport library builds automatically when its
dependencies are present:

| Library | Needs | Notes |
|---|---|---|
| `rest_chat_core` | C++17 compiler | Always built |
| `rest_chat_wire` | C++17 compiler | Always built |
| `rest_chat_http_client` | `libcurl` | Built when `find_package(CURL)` succeeds |
| `rest_chat_interceptor` | `libevent` + `zlib` | `google/net_http` + Abseil are fetched via CMake FetchContent; disable with `-DREST_CHAT_BUILD_SERVER=OFF` |

## Prerequisites (Debian/Ubuntu)

```sh
sudo apt-get update
sudo apt-get install -y git cmake g++ pkg-config \
    libcurl4-openssl-dev libevent-dev zlib1g-dev
```

`git` is required at configure time so FetchContent can pull `google/net_http` and Abseil. To point
at a specific `net_http` repository or revision, pass `-DREST_CHAT_NET_HTTP_REPO=...` and/or
`-DREST_CHAT_NET_HTTP_TAG=...`.

## Build the Libraries

From `rest_chat/`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target rest_chat_core rest_chat_wire rest_chat_http_client rest_chat_interceptor -j
```

Link against `rest_chat_core`, `rest_chat_wire`, `rest_chat_http_client`, or
`rest_chat_interceptor`; each target propagates its public include directory and transitive
dependencies. The verification harness ([`verification/`](../verification/README.md)) links
`rest_chat_core`; the demo programs ([`demo/`](../demo/README.md)) link `rest_chat_http_client` and
`rest_chat_interceptor`.
