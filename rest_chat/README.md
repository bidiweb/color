# `rest_chat`

**`rest_chat` is a general spec for HTTP-based conversational communication between a client and
server.** It gives an ordinary stateless HTTP endpoint the guarantees that a bidirectional
conversation needs without exposing a stateful endpoint, and enables seamless server failover.

This directory contains the protocol specifications and a working C++17 reference implementation
(`namespace color::rest_chat`: transport-agnostic core library, verification harness, and a
runnable HTTP client/server demo).

---

## 1. Core Concept

Many services are *conversational*: every server message is a response caused by a client request,
and the order of those messages matters (for example, a high-frequency chatbot). Mapping this onto a
bidirectional stream creates a stateful API that is harder to scale and load-balance, and hides
request/response causality from serving infrastructure.

`rest_chat` keeps the endpoint **stateless** (only non-streamed HTTP `POST` request/response
exchanges, retried by an ordinary HTTP client) while guaranteeing well-defined communication
semantics even when multiple requests and responses are generated concurrently and may be
arbitrarily dropped, duplicated, or reordered.

→ Problem definition and communication properties: **[docs/spec.md](docs/spec.md)**

## 2. Implementation and Verification

The protocol logic lives in a small, transport-agnostic **core library** (`src/core/`). Its
correctness is validated by a verification harness (`verification/`) that runs the core over a
**simulated lossy network** (seeded drop / duplicate / delay / reorder) across randomized runs and
asserts on every run:

- **Safety** — client and server agree on one identical total-ordered history (cross-checked by a
  rolling history hash piggybacked on messages);
- **Exactly-once** — each request is processed once despite retries and duplicates;
- **Liveness** — every request is eventually answered; and
- **Bounded buffers** — server retransmission buffers, staging queues, and per-request deltas stay
  bounded independent of conversation length.

→ Verification guide, invariants, and bounds: **[verification/README.md](verification/README.md)** ·
library targets: **[src/README.md](src/README.md)**

## 3. Basic HTTP Protocol

A conversation is carried entirely in HTTP headers on ordinary HTTP `POST` request/response
exchanges:

**Request headers**

| Header | Meaning |
|---|---|
| `Rest-Chat-Seq` | This request's ID — contiguous and monotonic (`1, 2, 3, …`). |
| `Rest-Chat-Ack-Base` | Low-water mark: all responses with ID `< base` have been received. |
| `Rest-Chat-Ack-New` | Responses received since the previous request, **in receipt order**. |
| `Rest-Chat-Hash` *(optional)* | Verification only — running hash of the client's committed history. |

**Response headers:** `Rest-Chat-Seq` (echoes the request ID), optional `Rest-Chat-Hash`, and
optional `Rest-Chat-No-Op` (on acknowledgement-only replies to post-release duplicates).

**Client behavior:** assign the next `Rest-Chat-Seq`, acknowledge received responses
(`Rest-Chat-Ack-Base` + `Rest-Chat-Ack-New`), and retransmit the identical frozen request until a
response arrives. A plain HTTP client with transport-level retry suffices; no "rich client" is
required.

**Server behavior:** commit requests in ID order, invoke the application exactly once per request
(retries return the buffered response, never a re-execution), and buffer each response until the
client acknowledges it.

→ Full wire format, state machines, examples, and safety proof: **[docs/protocol.md](docs/protocol.md)**

## 4. Server Failover

Failover layers on top of the basic protocol **without changing the client's core algorithm** —
steady-state requests remain byte-identical.

The server periodically **checkpoints** its bounded active state so a replacement server process can
restore it on startup. Because a periodic checkpoint may lag behind a crash, the replacement server
may lack recent history — in particular responses the client already received. When it sees an
acknowledgement referencing missing history, it replies `503` with `Rest-Chat-Recover: from=<pos>`;
the client sends a one-shot JSON history **replay** (`Rest-Chat-Replay: <pos>`), the server rebuilds
the exact history, and the conversation continues transparently.

→ Failover specification: **[docs/failover.md](docs/failover.md)**

## 5. Demo

The same core runs over real HTTP: a **libcurl** client and a **`google/net_http`** interceptor
server on one machine. The client injects request/response drops and retransmits; with `--hash`
enabled, both sides cross-check their history and a clean run reports `hash mismatches=0`. More
details: **[demo/README.md](demo/README.md)**.

### Prerequisites (Debian/Ubuntu)

```sh
sudo apt-get update
sudo apt-get install -y git cmake g++ pkg-config \
    libcurl4-openssl-dev libevent-dev zlib1g-dev
```

### Get the Source

```sh
git clone https://github.com/bidiweb/color.git
cd color/rest_chat
```

### Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Run (Same Machine)

```sh
# Terminal 1 — server (one process == one conversation).
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash

# Terminal 2 — client dropping ~30% of requests and responses.
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 20 --interval-ms 1000 --drop 0.3 --drop-resp 0.3 --hash
```

The server prints a `[commit]` line per request as it commits in order; the client prints each
delivered reply and every retransmitted attempt. Despite the drops, the conversation advances in
order and finishes with `hash mismatches=0`.

With higher concurrency and out-of-order arrivals:

```sh
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 40 --parallel 4 --interval-ms 20 --drop 0.4 --drop-resp 0.4 --hash
```

### Failover Demo

Give the server a checkpoint file so it periodically persists its state and restores from it on
startup. Kill the server mid-conversation and restart it on the same port — the client continues
seamlessly:

```sh
# Terminal 1 — server checkpointing every 5 commits.
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash \
    --checkpoint /tmp/rest_chat.ckpt --checkpoint-every 5

# Terminal 2 — longer client run.
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 100 --interval-ms 200 --drop 0.2 --drop-resp 0.2 --hash

# Terminal 1 — Ctrl-C (or kill -9) the server, then restart with the same command:
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash \
    --checkpoint /tmp/rest_chat.ckpt --checkpoint-every 5
```

On restart the server prints `restored from checkpoint … (committed_upto=N)`, the client prints a
`[recover] … replayed K history events` line as it replays the lagged tail, and the run completes
with `hash mismatches=0`.
