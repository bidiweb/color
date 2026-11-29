# `bidi_rpc` Implementation Requirements

## Core Protocol and Implementation

- Implement the `bidi_rpc` protocol satisfying the safety, liveness, and bounded-buffer properties
  defined in [spec.md](spec.md).
- Keep the protocol core transport-agnostic so the same state machines run over both the simulated
  verification network and real HTTP transports.

### Client

1. Use `libcurl` as the HTTP client.
2. Provide a thin C++ wrapper over the `libcurl` API whose sole added behavior is failure injection
   (randomly dropping outgoing requests or incoming responses).
3. Injected failures trigger immediate HTTP request retries handled at the transport layer (outside
   the `bidi_rpc` core logic).
4. Client library source lives under `bidi_rpc/src/client/`.

### Server (Framework)

1. Use [`google/net_http`](https://github.com/google/net_http) (multi-threaded) as the HTTP server.
2. Implement `bidi_rpc` using the server-side `RequestInterceptor` API as a reusable,
   framework-level C++ library (`bidi_rpc/src/server/`).
3. Verification and demo runs rely on client-side failure injection only.
4. `bidi_rpc` is transparent to RPC application logic; the ordered request/response history is
   exposed to the application as the conversation state.

### REST Protocol Design

1. Assign a unique, contiguous, monotonic request ID header (`Bidi-Rpc-Seq`) on each request, echoed
   back on the corresponding response.
2. Carry acknowledgement headers (`Bidi-Rpc-Ack-Base` and `Bidi-Rpc-Ack-New`) on each request
   identifying the responses known to the client when the request was generated, preserving receipt
   order despite gaps from concurrent out-of-order responses.
3. Document the wire format, state machines, and correctness proof in [protocol.md](protocol.md).

### Verification

1. Prove and empirically verify that `bidi_rpc` guarantees client and server observe the identical
   total-ordered request/response history.
2. Provide a fuzzy client/server driver (`bidi_rpc/verification/src/`) where client requests carry
   timestamps (plus random nonces) and server responses return server timestamps.
3. Inject random request/response drops, duplicates, and reordering.
4. Verify all properties in [spec.md](spec.md), including cross-checking a rolling history hash
   carried on messages to detect any divergence immediately.
5. Support timed soak runs (e.g., up to 5 minutes on a single machine).

### Demo

1. Provide runnable client and server executables (`bidi_rpc/demo/src/`) over real HTTP, slowed to a
   human-readable message rate and printing per-message events to illustrate the protocol in action.
2. Document install, build (CMake only), and run steps in [../demo/README.md](../demo/README.md).

## Failover Support

### Protocol Design

1. Specify the server failover protocol in [failover.md](failover.md), including the logical
   checkpoint data structure and the `503`/replay recovery handshake.

### Implementation and Verification

1. Periodically persist the server's active state to a local JSON checkpoint file using atomic
   replacement.
2. Support server stop/restart (simulated in verification and real process restart in the demo),
   restoring state from the checkpoint on startup.
3. Keep the client's core conversational algorithm unchanged; on a `503` recovery signal, the client
   replays its missing history suffix in a JSON envelope and resumes retrying pending requests.
4. Verify safety, exactly-once, liveness, and bounded buffers across failovers with the same
   verification harness.

### Demo

1. Reuse the real-HTTP demo with `--checkpoint` enabled on the server.
2. Kill and restart `bidi_rpc_server` on the same port and observe the conversation continue
   seamlessly with `hash mismatches=0`.
