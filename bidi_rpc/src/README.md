# `bidi_rpc` Libraries (`src/`)

The transport-agnostic `bidi_rpc` core, failover JSON serializer, and the two real-HTTP transport
libraries built on top of them. These are libraries only — runnable client/server executables live
in [`demo/`](../demo/README.md).

```text
src/core/     bidi_rpc_core         — transport-agnostic protocol core
src/wire/     bidi_rpc_wire         — JSON serialization for failover checkpoint & replay
src/client/   bidi_rpc_http_client  — libcurl client transport (CurlTransport)
src/server/   bidi_rpc_interceptor  — bidi_rpc as a google/net_http RequestInterceptor
```

## Design Notes

- **Transport-agnostic core (`src/core/`):** `BidiRpcClient` and `BidiRpcServer` contain all
  protocol state machines with zero networking dependencies, so the same code runs over both the
  simulated verification network and real HTTP transports.
- **Client transport (`src/client/`):** `CurlTransport` is a thin C++ wrapper over `libcurl` whose
  sole added behavior is client-side failure injection (randomly dropping outgoing requests or
  incoming responses). Retries happen at the transport layer in `BidiRpcHttpClient` outside the
  protocol core.
- **Server interceptor (`src/server/`):** `BidiRpcInterceptor` integrates with the multi-threaded
  [`google/net_http`](https://github.com/google/net_http) `RequestInterceptor` API as a reusable
  framework library. `bidi_rpc` is transparent to RPC application logic, exposing the committed
  total-ordered request/response history as the conversation state. Verification and demo setups
  rely on client-side failure injection only.

## What Builds When

The core and wire libraries always build. Each HTTP transport library builds automatically when its
dependencies are present:

| Library | Needs | Notes |
|---|---|---|
| `bidi_rpc_core` | C++17 compiler | Always built |
| `bidi_rpc_wire` | C++17 compiler | Always built |
| `bidi_rpc_http_client` | `libcurl` | Built when `find_package(CURL)` succeeds |
| `bidi_rpc_interceptor` | `libevent` + `zlib` | `google/net_http` + Abseil are fetched via CMake FetchContent; disable with `-DBIDI_RPC_BUILD_SERVER=OFF` |

## Prerequisites (Debian/Ubuntu)

```sh
sudo apt-get update
sudo apt-get install -y git cmake g++ pkg-config \
    libcurl4-openssl-dev libevent-dev zlib1g-dev
```

`git` is required at configure time so FetchContent can pull `google/net_http` and Abseil. To point
at a specific `net_http` repository or revision, pass `-DBIDI_RPC_NET_HTTP_REPO=...` and/or
`-DBIDI_RPC_NET_HTTP_TAG=...`.

## Build the Libraries

From `bidi_rpc/`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bidi_rpc_core bidi_rpc_wire bidi_rpc_http_client bidi_rpc_interceptor -j
```

Link against `bidi_rpc_core`, `bidi_rpc_wire`, `bidi_rpc_http_client`, or `bidi_rpc_interceptor`;
each target propagates its public include directory and transitive dependencies. The verification
harness ([`verification/`](../verification/README.md)) links `bidi_rpc_core`; the demo programs
([`demo/`](../demo/README.md)) link `bidi_rpc_http_client` and `bidi_rpc_interceptor`.
