# `bidi_rpc` Verification Harness

Exercises and verifies the `bidi_rpc` protocol's safety, exactly-once, liveness, and bounded-buffer
properties by driving the transport-agnostic core (`BidiRpcClient` and `BidiRpcServer`) over a
deterministic, seeded lossy network (`SimLink`) that injects drops, duplicates, delays, and
reordering — with optional mid-run server failovers.

Pure C++17 + CMake with no external dependencies, so it builds and runs standalone even when
`libcurl` / `libevent` are not installed.

## Layout

```text
src/core/                   transport-agnostic bidi_rpc core (bidi_rpc_core)
  bidi_rpc_message.h        Request / Response wire structs
  bidi_rpc_history.h/.cc    committed history + rolling FNV-1a hash
  bidi_rpc_checkpoint.h     Checkpoint / Replay failover structs
  bidi_rpc_client.h/.cc     BidiRpcClient state machine
  bidi_rpc_server.h/.cc     BidiRpcServer state machine
verification/
  CMakeLists.txt            bidi_rpc verification target + ctest suites
  README.md                 this document
  src/
    sim_network.h           SimLink: seeded drop / duplicate / delay / reorder
    checker.h               invariant checker (safety + exactly-once + liveness + bounds)
    fuzz_main.cpp           fuzzy driver, CLI, multi-seed and timed soak loop
```

## Requirements

- CMake ≥ 3.19
- A C++17 compiler (`g++` or `clang++`)

## Build & Run

From `bidi_rpc/`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bidi_rpc_verify -j
./build/verification/bidi_rpc_verify
```

Expected output ends with `ALL RUNS PASSED`. The exit code is non-zero if any seed fails.

Run the bundled `ctest` suites (smoke, high-loss, and failover):

```sh
ctest --test-dir build --output-on-failure
```

## How the Harness Works

For each seed, `fuzz_main.cpp` constructs a fresh `BidiRpcClient`, `BidiRpcServer`, and two
`SimLink` channels (`client → server` and `server → client`), then runs a discrete virtual-time
loop:

1. **Generate (stochastic arrivals).** Each tick draws `Poisson(--rate)` new requests, capped by
   the flow-control window `--parallel` (maximum outstanding requests). Stochastic bursts, gaps, and
   idle ticks exercise varied interleavings rather than a single fixed cadence. Each request body
   carries a timestamp and random nonce; the server replies with its own timestamp.
2. **Retransmit.** Any outstanding request past `--rto` ticks is retransmitted byte-identically
   (transport-level retry).
3. **Deliver requests.** `SimLink` delivers due requests (having applied seeded drops, duplicates,
   and random latency spread causing reordering). If a post-failover server emits a `503` recovery
   signal, the harness invokes `client.build_replay(...)` and `server->ingest_replay(...)` inline
   and reprocesses the request.
4. **Deliver responses.** Due responses reach `BidiRpcClient::on_response`, which records receipt
   order and checks piggybacked hashes.

After `--steps` generation ticks, a **drain phase** stops generating new requests while continuing
retransmissions until all requests are answered and both links are empty, allowing liveness to be
asserted.

## Checked Invariants (`src/checker.h`)

| Check | Property ([spec.md](../docs/spec.md), [protocol.md](../docs/protocol.md)) | Assertion |
|---|---|---|
| **Safety (prefix)** | Single identical total order | Without failover, server's committed history is an exact event-for-event prefix of the client's. |
| **Safety (final hash)** | Cross-failover history agreement | Always asserts `client.history().cur_hash() == server.history().cur_hash()`. |
| **Hash (wire)** | Runtime prefix agreement | Zero piggybacked `Bidi-Rpc-Hash` mismatches occurred during the run. |
| **Exactly-once** | At-most-once / exactly-once execution | Application callback invoked exactly once per committed `seq` (despite drops & duplicates). |
| **Liveness** | Progress under loss | After drain, every issued request `1..issued` was committed by the server and received by the client. |
| **Bounded** | Bounded buffers | Max `resp_buffer`, `pending_reqs` staging, and `ack_new` sizes stay within a window-derived envelope independent of run length. |

The checker is validated by negative testing (e.g., breaking receipt order in `ack_new` or breaking
replay ingestion causes immediate history-divergence and hash-mismatch failures).

### Failover Verification

With `--failovers N`, the harness injects `N` server crashes at evenly spaced ticks during the
generation phase. At each crash, it replaces `BidiRpcServer` with a fresh instance restored from the
most recent checkpoint (captured every `--ckpt-interval` ticks, so it lags the crash) while leaving
`BidiRpcClient` untouched. The next post-failover request triggers the `503`/replay handshake
([failover.md](../docs/failover.md)), and correctness across the boundary is verified by final
history-hash convergence, zero wire hash mismatches, exactly-once execution, liveness, and bounded
buffers.

### Bounded-Buffer Envelope

The harness asserts `max_resp_buffer`, `max_pending`, and `max_ack_new` each stay within a constant
that depends only on run parameters, never on `--steps`:

```text
bound = 4 * (parallel + max_latency) + 16
```

With in-flight requests capped by `--parallel` and per-hop latency capped by `--max-latency`, each
buffer scales as `O(parallel + max_latency)`. The `4 * (...) + 16` envelope provides generous
headroom against jitter while catching any leak that grows with run length.

## CLI Options

```text
--seeds N          number of random seeds to run               (default 100)
--base-seed S      first seed (runs S..S+N-1; reproducible)    (default 1)
--steps K          generation-phase length in ticks            (default 2000)
--parallel P       max requests in flight (window)             (default 8)
--rate f           mean new requests per tick (Poisson)        (default 2.0)
--drop f           per-copy drop probability                   (default 0.30)
--dup f            per-delivery duplication probability        (default 0.10)
--max-latency L    max per-hop delay in ticks (reordering)     (default 5)
--rto R            retransmit timeout in ticks                 (default 6)
--failovers N      inject N server crashes/restarts            (default 0)
--ckpt-interval K  ticks between server checkpoints            (default 40)
--minutes M        run seeds until M minutes wall-clock elapse (default 0)
--verbose          print a per-message event trace
```

## Examples

```sh
./build/verification/bidi_rpc_verify --seeds 500
./build/verification/bidi_rpc_verify --drop 0.8 --dup 0.5
./build/verification/bidi_rpc_verify --failovers 3 --drop 0.4
./build/verification/bidi_rpc_verify --minutes 5
./build/verification/bidi_rpc_verify --seeds 1 --steps 6 --verbose
```

## Implementation Notes

- **Hash function.** The core uses a 64-bit FNV-1a rolling chain (`src/core/bidi_rpc_history.cc`)
  to keep `bidi_rpc_core` dependency-free. Swapping in another rolling hash (such as SHA-256) is
  isolated to `bidi_rpc_history.cc`.
- **Virtual time.** Runs execute on a discrete tick clock for determinism and speed; use
  `--minutes` for a wall-clock-bounded soak run.
