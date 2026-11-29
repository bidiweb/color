# `rest_chat` Server Failover Specification

This document specifies server failover layered on top of the `rest_chat` HTTP protocol
([protocol.md](protocol.md)). Failover enables seamless recovery across server restarts or process
migrations while preserving all safety, exactly-once, and liveness guarantees.

---

## 1. Overview: Unchanged Core Client Algorithm

Failover does not alter the steady-state `rest_chat` wire protocol or the client's core algorithm.
The client continues assigning monotonic `Rest-Chat-Seq` IDs, carrying frozen
`Rest-Chat-Ack-Base` / `Rest-Chat-Ack-New` acknowledgements, retransmitting until a response
arrives, and ignoring duplicates. Steady-state traffic is byte-identical with or without failover.

Failover layers one orthogonal **recovery handshake** on top:

- Because periodic server checkpoints can lag behind a crash, a replacement server may be missing a
  recent tail of the conversation — specifically, responses the client already received after the
  last checkpoint.
- **Unanswered requests** in that post-checkpoint tail are recovered automatically: the client is
  still retransmitting them, so the new server simply processes them once.
- **Answered responses** in that tail will not be re-requested by the client, and reprocessing them
  could produce a different payload and break history agreement. The client is the only surviving
  holder of those responses.
- When the replacement server sees an acknowledgement referencing history it lacks, it replies `503`
  with `Rest-Chat-Recover: from=<pos>`. The client responds with a one-shot JSON history replay
  (`Rest-Chat-Replay: <pos>`), the server rebuilds its committed frontier, and normal traffic
  resumes transparently to the application.

---

## 2. Goal and Failure Model

- **Single active server role.** One logical client talks to one active server process at a time;
  failover replaces that process with another (e.g., crash and restart on the same port, drain and
  migration, or routing to a new instance).
- **Crash-stop.** The serving process may stop at any instant. A replacement initialized from the
  persisted checkpoint plus client replay resumes with all safety and liveness properties intact.
- **Lagging periodic checkpoints.** The server persists its active state periodically (a local JSON
  file in the reference implementation; shared/durable storage in production). Any gap between the
  last checkpoint and the crash is recovered at runtime from the client.

---

## 3. Server Checkpoint

The server periodically persists its **bounded active state** — not the full settled history — so
checkpoint size stays independent of total conversation length.

| Field | Type | Meaning |
|---|---|---|
| `version` | integer | Schema version (`1`). |
| `committed_upto` | `uint64` | Highest `Rest-Chat-Seq` committed in order at checkpoint time. |
| `event_count` | `uint64` | Total committed history events (`R` and `r`) at checkpoint time — defines the exact replay boundary. |
| `history_hash` | `uint64` | Rolling history hash at the committed frontier so `Rest-Chat-Hash` re-converges after restore. |
| `buffer` | array | Committed-but-unacknowledged responses `{ seq, payload, hash }`, retained so the replacement server can answer retries for clients still waiting. |

The unacknowledged `buffer` entries **must** be persisted because the client has not received them
and therefore cannot replay them — the server is their sole holder (the mirror image of
post-checkpoint answered responses, which only the client holds). All already-acknowledged history
is compacted into `(committed_upto, event_count, history_hash)`.

### Persistence and Atomicity

Checkpoint writes use write-to-temp-then-rename (`<path>.tmp` → `<path>`) so a crash mid-write
leaves the previous intact checkpoint readable.

In the reference interceptor (`src/server/interceptor.cc`), checkpointing runs synchronously under
the conversation mutex every `N` commits (`--checkpoint-every N`), guaranteeing a consistent
snapshot with minimal complexity. Production deployments may snapshot under the lock and
serialize/fsync on a background or timer thread (e.g., every `T` ms or `N` commits, whichever comes
first).

### Checkpoint JSON Format (`src/wire/failover_json.cc`)

```json
{
  "version": 1,
  "committed_upto": 120,
  "event_count": 238,
  "history_hash": 11473528190441293811,
  "buffer": [
    { "seq": 118, "payload": "{\"srv_ts\":1783792800120,\"seq\":118}", "hash": 8872194012384719201 },
    { "seq": 120, "payload": "{\"srv_ts\":1783792800340,\"seq\":120}", "hash": 5491028374651920384 }
  ]
}
```

---

## 4. The `503`-and-Replay Recovery Protocol

Suppose the checkpoint captured `committed_upto = K` (at event index `event_count = pos`), while the
previous server reached `M >= K` before crashing.

1. **Detect.** The replacement server loads the checkpoint and receives a client request whose
   acknowledgement references history beyond `K` (`Rest-Chat-Ack-Base > K + 1`, or any ID in
   `Rest-Chat-Ack-New` is `> K`).
2. **Signal (`503`).** The server replies `HTTP 503 Service Unavailable` carrying:

   ```http
   Rest-Chat-Recover: from=<pos>
   ```

   where `<pos>` is the server's `event_count` (committed-history event index).

   *Why an event index instead of a `seq`:* A response `r<j>` can be committed late (when a much
   later request acknowledges it) and therefore appear in the history after requests with larger
   sequence numbers. Cutting by `seq` would drop such late-committed responses and break history
   order and hash convergence. Because the first `pos` committed events are provably identical on
   both sides, replaying the **suffix starting at event index `pos`** reconstructs the exact order.

3. **Replay.** The client sends a single `POST` to the same endpoint carrying:

   ```http
   Rest-Chat-Replay: <pos>
   Content-Type: application/json
   ```

   Echoing `<pos>` identifies which recovery round the replay answers. The JSON body encodes the
   client's committed history suffix from index `pos`, including received response payloads and
   echo hashes:

   ```json
   {
     "from": 238,
     "events": [
       { "t": "R", "seq": 121 },
       { "t": "r", "seq": 121, "payload": "{\"srv_ts\":1783792800500,\"seq\":121}", "hash": 9182736451928374651 },
       { "t": "R", "seq": 122 },
       { "t": "R", "seq": 123 },
       { "t": "r", "seq": 123, "payload": "{\"srv_ts\":1783792800710,\"seq\":123}", "hash": 1234567890123456789 },
       { "t": "r", "seq": 122, "payload": "{\"srv_ts\":1783792800620,\"seq\":122}", "hash": 9876543210987654321 }
     ]
   }
   ```

   The client retries the replay `POST` on delivery failures until it receives `200 OK`.

4. **Rebuild.** The server ingests the replay idempotently:
   - Any prefix of `events` already covered by `history.event_count()` is skipped (`skip = have - rp.from`).
   - For each `R<seq>`, the server appends `R<seq>` to its history, updates `req_hash[seq]` and
     `committed_upto`, and tentatively marks `seq` in `awaiting`.
   - For each `r<seq>`, the server appends `r<seq>` to its history, removes `seq` from `awaiting`
     (the client already holds that response), and drops `resp_buffer[seq]` if present.
   - Any `R<seq>` still in `awaiting` after ingestion had no response received by the client yet;
     when the client retransmits `seq`, the server executes the application once, buffers the
     response, and replies normally.
   - The server replies `200 OK` to the replay request.

5. **Resume.** The client resends the original request that received `503`, continues retransmitting
   any other in-flight requests, and issues new requests as usual.

Replay ingestion is **idempotent**: duplicate replays skip already-applied events, and a dropped
replay is simply re-triggered by the next `503`.

---

## 5. Client-Side Scope

The failover capability on the client is self-contained and orthogonal to the core algorithm:

- **Unchanged:** `Rest-Chat-Seq` assignment, `Rest-Chat-Ack-Base` / `Rest-Chat-Ack-New`
  construction, local history commit order, request freezing/retransmission, and duplicate
  suppression.
- **Added:** recognize `503` + `Rest-Chat-Recover: from=<pos>`, serialize the history suffix via
  `build_replay(from)`, `POST` it with `Rest-Chat-Replay: <pos>` until `200 OK`, and retry the
  original request.

A minimal HTTP client without recovery support still operates normally against non-failing servers
and fails safely (stalls on `503` rather than violating history safety) if a lagged failover occurs.

---

## 6. Failover Sequence

```text
old server: commit … K (checkpoint at event_count=pos) … K+1..M, send responses, CRASH
        │   (client keeps sending / retransmitting; failed connections retry)
        ▼
new server starts on the same endpoint
   ├─ load checkpoint -> committed_upto=K, event_count=pos, history_hash, buffer[]
   └─ accept requests
        ▼
client request P arrives (ack_base = B, ack_new = [...])
   ├─ B-1 <= K and all ack_new <= K -> server has required history -> serve normally
   └─ otherwise -> server is missing history -> reply 503 Rest-Chat-Recover: from=<pos>
            │
            ▼
   client -> POST Rest-Chat-Replay: <pos> + JSON events[pos..]
            │
            ▼
   server ingests replay, rebuilds history & hash, replies 200 OK
   client retries P and resumes normal steady-state traffic
```

---

## 7. Interaction with Core Mechanisms

- **Exactly-once.** After rebuild, `seq <= committed_upto` classifies retries into three disjoint
  cases: buffered in `resp_buffer` (resend), marked in `awaiting` (process once — client never saw a
  response), or neither (already acknowledged — reply `200 OK` with `Rest-Chat-No-Op: 1`).
- **Total order and hash convergence.** Because the replay reproduces the exact event suffix from
  `pos`, the rebuilt server's rolling hash re-converges to the client's hash and subsequent
  `Rest-Chat-Hash` checks continue to match.
- **Buffer release.** Post-failover acknowledgements release buffered responses identically to normal
  operation.
- **Staging.** Out-of-order uncommitted requests (`pending_reqs`) are not persisted in checkpoints;
  the client retransmits them naturally after failover.

---

## 8. Bounding Checkpoint and Replay Size

- **Checkpoint size** is `O(in-flight window)`: only unacknowledged responses live in `buffer[]`,
  while all settled history is folded into `(committed_upto, event_count, history_hash)`.
- **Replay size** is `O(checkpoint lag + in-flight window)`: the replay covers only events committed
  since the last persisted checkpoint.
- **Tuning:** Shorter checkpoint intervals reduce post-crash replay size and reprocessing work at
  the cost of more frequent persistence; longer intervals do the reverse.

---

## 9. Assumptions and Limits

- **Checkpoint availability.** The replacement server must be able to read the latest persisted
  checkpoint (same disk for local restart, shared/replicated storage for cross-host failover).
- **Single active server.** Failover transitions ownership sequentially; split-brain concurrent
  active servers for the same conversation are out of scope.
- **Client history retention.** The client must retain history events covering at least the
  checkpoint lag window (in the reference core, `color::rest_chat::Client` retains its history in
  memory for the conversation). In long-lived deployments where the client compacts old settled
  history, checkpoint lag must stay within the client's retained horizon.
- **Side effects of unanswered requests.** Requests committed after the last checkpoint whose
  responses never reached the client are re-executed on the replacement server. From the client's
  perspective this preserves exactly-once delivery, while stateful server applications should keep
  side effects tied to checkpointed/replayed conversation state.
