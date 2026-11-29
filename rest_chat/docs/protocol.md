# `rest_chat` HTTP Protocol Specification

This document specifies the `rest_chat` wire protocol over stateless HTTP `POST` request/response
exchanges, including its header contract, committed-history total order, client/server state
machines, worked HTTP wire examples, and safety/liveness proofs. For server failover recovery
layered on top of this protocol, see [failover.md](failover.md).

## Contents

1. Terminology, identifiers, and notation
2. HTTP mapping and header summary
3. Protocol mechanisms
4. Committed history and total order
5. Client behavior
6. Server behavior
7. History hashing (optional verification)
8. Worked examples
9. Safety argument
10. Liveness and bounded buffers
11. Design notes

---

## 1. Terminology, Identifiers, and Notation

- **Conversation.** One logical client communicating with one logical server endpoint over a series
  of non-streamed HTTP `POST` request/response exchanges.
- **Request ID (`seq`).** A strictly increasing integer assigned by the client to each distinct
  request, starting at `1` and incrementing by `1` (`1, 2, 3, …`). The ID space is **contiguous**
  with no gaps. A retry of a request reuses the identical `seq`, headers, and body; it is not a new
  request.
- **Response.** The server's reply to request `seq`. A response echoes back the request ID — there
  is no separate response ID space. In the message history, a request appears as `R<seq>` and its
  response appears as `r<seq>`.
- **Received (client).** A response is received the instant the client accepts the HTTP response for
  that `seq` for the first time.
- **Acknowledged (server).** A response `r<i>` is acknowledged once a subsequent request from the
  client reports `i` via its acknowledgement headers.
- **Committed.** An event (`R<seq>` or `r<i>`) is committed once placed at its final position in the
  total-ordered history (§4). Both sides commit events; the server's committed history is always a
  prefix of the client's.

Because parallel requests may be in flight and responses may arrive out of order, the set of
responses received by the client at any instant can be **non-contiguous** in `seq` (for example,
received `{1, 2, 4}`, missing `3`). Request IDs themselves never have gaps.

### Pseudocode Notation

Algorithms and state machines in §4–§6 are written in **informal, Python-like imperative
pseudocode** (language-agnostic, not executable as-is):

- **Control flow and formatting:** Indentation defines block scope; `#` starts a comment; `;`
  separates short sequential statements on the same line; standard keywords (`for ... in ...`,
  `if / else if / else`, `while`, `return`) have their usual imperative meanings.
- **Data structures:** `[]` denotes an ordered list, `{}` denotes a set or key-value map (indicated
  by the comment), `x in C` tests membership, and `append`, `add`, `remove`, `drop`, and `pop`
  mutate collections. `csv(list)` formats a list of integers as a comma-separated ASCII string.
- **Tokens, hashes, and HTTP I/O:** `R<seq>` and `r<seq>` denote request and response history
  events; `H0` denotes the initial hash seed `HashSeed("color/rest_chat/v1")` (§7). Forms such as
  `POST ...`, `send 200 { ... }`, `resend 200 { ... }`, and `reply 503 ...` denote HTTP message
  transmission. `assert` marks a runtime verification check active when optional `Rest-Chat-Hash`
  checking is enabled.
- **Atomicity:** Each state-machine handler (§5.2, §5.3, §6.2) executes atomically with respect to
  local conversation state (serialized under a mutex in concurrent transports).

---

## 2. HTTP Mapping and Header Summary

- **Method.** Every `rest_chat` message is an HTTP `POST`; the body is the opaque application
  payload (JSON in the reference demo). `POST` is safe to retransmit because `rest_chat` guarantees
  exactly-once execution.
- **Path.** `rest_chat` does not constrain the request URL/path; all protocol metadata travels in
  HTTP headers, allowing `rest_chat` to layer onto any `POST` endpoint.
- **One request → one response.** Steady-state messaging does not batch requests; concurrent
  requests use separate parallel HTTP `POST` request/response exchanges.
- **Transport-level retry.** Request and response delivery failures are handled below the core
  protocol by retransmitting the identical frozen `POST`. The core protocol sees delivered messages,
  which may be duplicated or reordered.

### Request Headers

| Header | Meaning |
|---|---|
| `Rest-Chat-Seq` | This request's ID `n` (contiguous, monotonic, starting at `1`). |
| `Rest-Chat-Ack-Base` | Cumulative low-water mark `b`: all responses with ID `< b` have been received (`1` initially). |
| `Rest-Chat-Ack-New` | Ordered comma-separated list of response IDs received since the previous request was generated, **in receipt order** (empty if none). |
| `Rest-Chat-Hash` *(optional)* | Verification only: client's running history hash immediately after committing `R<n>`. |

### Response Headers

| Header | Meaning |
|---|---|
| `Rest-Chat-Seq` | Echo of the request ID `n` being answered. |
| `Rest-Chat-Hash` *(optional)* | Verification only: server's running history hash immediately after committing `R<n>` (does not include `r<n>`, which is committed only when later acknowledged). |
| `Rest-Chat-No-Op` *(optional)* | Set to `1` on an acknowledgement-only empty reply when a duplicate retry arrives for an already-acknowledged request whose response buffer was released. |

### Formatting and Status Codes

- All integers are decimal ASCII; `Rest-Chat-Ack-New` is a comma-separated list with no spaces
  (empty value means an empty list). Headers are human-readable so exchanges can be inspected or
  driven directly with `curl`.
- Application results — including application-level errors — travel in the HTTP `200 OK` response
  body.
- HTTP `503 Service Unavailable` with `Rest-Chat-Recover` is reserved for failover recovery (see
  [failover.md](failover.md)).
- `Rest-Chat-Hash` is strictly optional: omitting or ignoring it does not affect ordering,
  exactly-once execution, or buffer release. It is enabled in verification and demo runs to detect
  history divergence immediately on the wire.

---

## 3. Protocol Mechanisms

`rest_chat` relies on three mechanisms:

1. **Request ID (`Rest-Chat-Seq`).** Serves as the idempotency/deduplication key for exactly-once
   execution and the primary ordering key for commits.
2. **Split acknowledgement (`Rest-Chat-Ack-Base` + `Rest-Chat-Ack-New`).** Both fields are
   **frozen** when a request is first generated and resent byte-identically on every retry:
   - `Rest-Chat-Ack-Base = b` is the cumulative low-water mark ("all responses with ID `< b` have
     been received"). It is non-decreasing across `seq`, drives server buffer release, and bounds
     state.
   - `Rest-Chat-Ack-New = [i₁, i₂, …]` is the ordered list of responses received since the preceding
     request was generated, **in client receipt order**. It conveys exact intra-window response
     ordering to the server.
   Together, they establish causal happens-before edges: every acknowledged response happened before
   the acknowledging request.
3. **Rolling history hash (`Rest-Chat-Hash`, optional).** A rolling digest over committed history
   events, piggybacked on requests and responses so peers can incrementally self-check agreement at
   every prefix (§7).

---

## 4. Committed History and Total Order

### 4.1 Definition

The **committed history** `H` is a single interleaved sequence of request events `R<seq>` and
response events `r<seq>`. Both client and server construct `H` by the same deterministic procedure
from the per-request frozen deltas `new(X) = Rest-Chat-Ack-New(X)` for `X = 1, 2, 3, …`:

```text
H = []
for X = 1, 2, 3, …:                # request IDs, in strict order
    for i in new(X):               # frozen, receipt-ordered delta
        append r<i> to H
    append R<X> to H
```

In words: **requests are ordered by ID; each response `r<i>` is placed immediately before the first
request that acknowledges it, and responses acknowledged by the same request appear in the exact
order the client received them.**

For example, if requests `2` and `3` are issued concurrently and response `3` reaches the client
before response `2`, the resulting history is:

```text
R1  r1  R2  R3  r3  r2  R4
```

### 4.2 Proof of Identical Total Order

Let `new(X)` denote request `X`'s frozen `Rest-Chat-Ack-New` list.

- **Lemma 1 (Each response is committed once).** The client appends a received response `i` to its
  pending delta on first receipt and drains that delta into `new(X)` when generating the next
  request `X`. Because first receipt happens at a single instant, `i` appears in `new(X)` for at
  most one `X`. Across all `X`, the `new(X)` lists partition the received responses while preserving
  receipt order.
- **Lemma 2 (`r<i>` always follows `R<i>`).** If `i ∈ new(X)`, the client received `r<i>` before
  generating `X`, which implies `R<i>` was generated before `R<X>` and therefore `i < X`. The
  procedure appends `R<i>` at iteration `i` and `r<i>` at iteration `X > i`.
- **Lemma 3 (Both peers use identical `new(X)`).** `Rest-Chat-Ack-New(X)` is frozen at generation
  time and retransmitted verbatim on every retry (§5). The server commits `X` only from a delivered
  copy of request `X` (§6). Thus the server's `new(X)` equals the client's `new(X)` for every `X`
  the server has committed.
- **Theorem (Prefix identity).** Because the construction of `H` is a pure function of
  `new(1), new(2), …`, by Lemma 3 both sides evaluate the same function on identical inputs up to
  the server's committed frontier `committed_upto`. Therefore, the server's committed history is
  always an exact event-for-event prefix of the client's committed history. ∎

Because the server commits in strict request-ID order (§6), the server application always observes a
consistent, gap-free prefix as the conversation state.

---

## 5. Client Behavior

### 5.1 State

```text
next_seq    = 1      # next request ID to assign
received    = {}     # set of response IDs received
pending_new = []     # responses received since previous request, in receipt order
base        = 1      # 1 + longest contiguous prefix 1..m all in received
history     = []     # ordered list of committed events (R<seq>, r<seq>)
cur_hash    = H0     # running committed-history hash (§7)
req_hash    = {}     # seq -> hash after committing R<seq>
inflight    = {}     # seq -> frozen request to retransmit until answered
```

### 5.2 Generating a Request (Payload `p`)

```text
seq = next_seq;  next_seq += 1
new = pending_new;  pending_new = []

for i in new:
    append r<i> to history;  cur_hash = Hash(cur_hash, "r" + i)
append R<seq> to history;    cur_hash = Hash(cur_hash, "R" + seq)
req_hash[seq] = cur_hash

msg = POST <application-defined path>
      Rest-Chat-Seq: seq
      Rest-Chat-Ack-Base: base
      Rest-Chat-Ack-New: csv(new)
      Rest-Chat-Hash: cur_hash        # optional
      body: p

inflight[seq] = msg                   # frozen; retries resend verbatim
transport.send(msg)                   # transport retries on loss
```

### 5.3 On Receiving a Response (`seq = i`, optional `hash = hs`, `no_op`, `body`)

```text
if i in received:
    return                            # ignore duplicate delivery

if hs present and hash checking enabled:
    assert hs == req_hash[i]          # server history agrees up to R<i>

received.add(i)
if not no_op:
    pending_new.append(i)             # record receipt order for next request
while base in received:
    base += 1                         # advance cumulative low-water mark

inflight.remove(i)                    # stop retrying seq i
if not no_op:
    deliver(i, body) to application
```

---

## 6. Server Behavior

### 6.1 State

```text
committed_upto = 0    # highest seq with R1..R<committed_upto> all committed
pending_reqs   = {}   # seq -> staged request waiting for earlier gaps to fill
history        = []   # ordered list of committed events (R<seq>, r<seq>)
cur_hash       = H0   # running committed-history hash (§7)
req_hash       = {}   # seq -> hash after committing R<seq>
resp_buffer    = {}   # seq -> buffered response payload, kept until acked
awaiting       = {}   # set of replayed seqs still awaiting retransmission (failover.md)
```

### 6.2 On Receiving a Request `(seq, ack_base, ack_new, hash, payload)`

```text
# 0. Failover recovery check (see failover.md).
if ack_base > committed_upto + 1 or any i in ack_new has i > committed_upto:
    reply 503 with Rest-Chat-Recover: from=<history.event_count>
    return

# 1. Release buffered responses confirmed received by the client.
for j in resp_buffer where j < ack_base:
    drop resp_buffer[j]
for i in ack_new:
    drop resp_buffer[i]

# 2. Exactly-once deduplication for already-committed requests.
if seq <= committed_upto:
    if seq in resp_buffer:
        resend 200 { Rest-Chat-Seq: seq, Rest-Chat-Hash: req_hash[seq], body: resp_buffer[seq] }
    else if seq in awaiting:          # post-failover unanswered request (see failover.md)
        resp = application.process(seq, payload, history)
        resp_buffer[seq] = resp;  awaiting.remove(seq)
        send 200 { Rest-Chat-Seq: seq, Rest-Chat-Hash: req_hash[seq], body: resp }
    else:
        send 200 { Rest-Chat-Seq: seq, Rest-Chat-Hash: req_hash[seq], Rest-Chat-No-Op: 1, body: "" }
    return

# 3. Stage and commit contiguously in strict ID order.
pending_reqs[seq] = (ack_base, ack_new, hash, payload)
while (committed_upto + 1) in pending_reqs:
    X = committed_upto + 1
    r = pending_reqs.pop(X)
    for i in r.ack_new:
        append r<i> to history;  cur_hash = Hash(cur_hash, "r" + i)
    append R<X> to history;      cur_hash = Hash(cur_hash, "R" + X)
    req_hash[X] = cur_hash
    if r.hash present and hash checking enabled:
        assert r.hash == cur_hash

    committed_upto = X
    resp = application.process(X, r.payload, history)
    resp_buffer[X] = resp
    send 200 { Rest-Chat-Seq: X, Rest-Chat-Hash: req_hash[X], body: resp }
```

Key properties:

- **In-order commit.** Requests arriving ahead of a gap are staged in `pending_reqs`, and their HTTP
  responses are deferred until the gap fills.
- **Application transparency.** The application runs in committed order and sees a gap-free
  conversation history.
- **Exactly-once.** `committed_upto` and `resp_buffer` guarantee `application.process` executes at
  most once per `seq`; retries of lost responses return the buffered payload without recomputation.

---

## 7. History Hashing (Optional Verification)

`Rest-Chat-Hash` is an optional verification mechanism that lets client and server cross-check
history equality at runtime. It carries no functional protocol state and may be omitted or ignored.

A rolling hash chains over committed event tokens (`"R<seq>"` or `"r<seq>"`):

```text
h_0 = HashSeed("color/rest_chat/v1")
h_k = HashStep(h_{k-1}, token_k)
```

- **Reference implementation (`src/core/history.cc`):** uses a dependency-free 64-bit FNV-1a chain
  seeded with `"color/rest_chat/v1"`, mixing the 8 little-endian bytes of `h_{k-1}`, `':'`, and the
  ASCII event token (`"R<n>"` or `"r<n>"`), serialized in HTTP headers as unsigned decimal ASCII.
  Any deterministic rolling hash (such as SHA-256 chaining) works identically as long as both peers
  agree on the function.

**What each message carries and checks:**

- Request `X` carries `Rest-Chat-Hash = req_hash[X]` (client hash after committing `new(X)` and
  `R<X>`). When the server commits `X`, it checks equality against its recomputed hash — verifying
  both request and prior response ordering through `R<X>`.
- Response `X` carries `Rest-Chat-Hash = req_hash[X]` (server hash after committing `R<X>`). The
  client checks equality against its own `req_hash[X]` upon receipt.

A response does not include its own `r<X>` token because `r<X>` is not committed until a subsequent
request acknowledges it; its placement is verified when that acknowledging request round-trips.

> Note: The worked examples in §8 use symbolic tags (`h1`, `h2`, …) in place of 64-bit decimal
> integers for readability.

---

## 8. Worked Examples

Consider the running history and symbolic rolling hashes:

```text
event:  R1   r1   R2   R3   r3   r2   R4
hash:   h1   h2   h3   h4   h5   h6   h7
```

### 8.1 Simple Sequential Exchange

Client sends request 1 (`Ack-Base: 1`, empty `Ack-New`), committing `R1` → `h1`:

```http
POST /rest_chat
Rest-Chat-Seq: 1
Rest-Chat-Ack-Base: 1
Rest-Chat-Ack-New:
Rest-Chat-Hash: h1
Content-Type: application/json

{"cli_ts":1783792800000}
```

Server commits `R1`, checks `h1`, invokes the application, buffers the response, and replies:

```http
HTTP/1.1 200 OK
Rest-Chat-Seq: 1
Rest-Chat-Hash: h1
Content-Type: application/json

{"srv_ts":1783792800004,"seq":1}
```

Client receives `r1` (verifies `h1`), records `1` in `pending_new`, and advances `base` to `2`.
Request 2 acknowledges `r1`, committing `r1, R2` → `h3`:

```http
POST /rest_chat
Rest-Chat-Seq: 2
Rest-Chat-Ack-Base: 2
Rest-Chat-Ack-New: 1
Rest-Chat-Hash: h3
Content-Type: application/json

{"cli_ts":1783792801000}
```

On receiving request 2, the server releases `r1` from `resp_buffer` and commits `r1, R2` (`h2, h3`).

### 8.2 Parallel Requests with Out-of-Order Responses

After receiving `r1`, the client issues requests `2` and `3` concurrently before either response
returns:

```http
POST /rest_chat   Rest-Chat-Seq: 2  Rest-Chat-Ack-Base: 2  Rest-Chat-Ack-New: 1   Rest-Chat-Hash: h3
POST /rest_chat   Rest-Chat-Seq: 3  Rest-Chat-Ack-Base: 2  Rest-Chat-Ack-New:     Rest-Chat-Hash: h4
```

The server commits `r1, R2` and then `R3`, sending both replies — suppose the network delivers
response `3` before response `2`:

```http
200 OK   Rest-Chat-Seq: 3   Rest-Chat-Hash: h4     # arrives first
200 OK   Rest-Chat-Seq: 2   Rest-Chat-Hash: h3     # arrives second
```

Client receipt order is `r3` then `r2`, so `pending_new = [3, 2]` and `base` advances to `4`.
Request 4 freezes that receipt order:

```http
POST /rest_chat
Rest-Chat-Seq: 4
Rest-Chat-Ack-Base: 4
Rest-Chat-Ack-New: 3,2
Rest-Chat-Hash: h7
```

Both sides commit `r3, r2, R4`, agreeing on `R1 r1 R2 R3 r3 r2 R4`, and the server releases `r2`
and `r3` from `resp_buffer`.

### 8.3 Dropped Request and Transport Retry

If outgoing request 2 is dropped, the transport re-POSTs the byte-identical frozen request. The
server sees `seq = 2` for the first time on the retry and executes it once.

### 8.4 Dropped Response and Exactly-Once Recovery

If the server commits request 2 and sends `r2`, but the response is dropped before reaching the
client, the client retransmits the identical request 2. The server sees `2 <= committed_upto` with
`2` still in `resp_buffer` and resends the buffered response without re-invoking the application.

### 8.5 Buffer Release

When a request arrives with `Rest-Chat-Ack-Base: b` and `Rest-Chat-Ack-New: [...]`, the server drops
all buffered responses with ID `< b` as well as every ID listed in `Rest-Chat-Ack-New`. Continued
client progress ensures buffered responses are promptly freed.

### 8.6 Hash Mismatch Detection

If a bug caused the server to commit `r2` before `r3` in §8.2, its recomputed hash at `R4` would be
`h7' != h7`, immediately flagging the divergence on `Rest-Chat-Hash`.

---

## 9. Safety Argument

| Property ([spec.md](spec.md)) | How `rest_chat` Satisfies It |
|---|---|
| **Ordered requests** | Contiguous monotonic `Rest-Chat-Seq`; commits advance strictly in ID order (`1, 2, 3, …`). |
| **Every request answered** | Client retransmits frozen requests until a response arrives; server replies to every committed request. |
| **Symmetric response receipt** | Server buffers `r<i>` until the client acknowledges `i` via `Rest-Chat-Ack-Base`/`Rest-Chat-Ack-New`. |
| **Causal & ordered response acks** | Frozen `Rest-Chat-Ack-New` records exact client receipt order; §4 places each acknowledged `r<i>` before the acknowledging request. |
| **Exactly-once processing** | `committed_upto` + `resp_buffer` deduplicate by `seq`; retries resend buffered replies without re-executing the application. |
| **Single identical total order** | §4.2 theorem: both sides apply the same deterministic procedure to identical frozen `new(X)` inputs; `Rest-Chat-Hash` detects any divergence at runtime. |

---

## 10. Liveness and Bounded Buffers

- **Progress under loss.** Any dropped request or response triggers transport retransmission of the
  identical `POST`. Under fair loss (not every copy dropped forever), each request is eventually
  delivered and committed in ID order, and each response is eventually delivered.
- **Bounded buffers.** Under a bounded client in-flight window (`parallel`), three server/wire
  quantities stay bounded independent of total conversation length:
  - *Server response buffer (`resp_buffer`)* — each response is released once acknowledged by the
    client's next request, bounding it by the active window plus in-flight latency.
  - *Server staging (`pending_reqs`)* — holds only out-of-order requests waiting behind a gap,
    bounded by the client's in-flight window.
  - *Per-request delta (`Rest-Chat-Ack-New`)* — holds only responses received since the preceding
    request, bounded by the same window.

---

## 11. Design Notes

- **Why split `Ack-Base` and `Ack-New`.** A cumulative set alone cannot convey the client's receipt
  order among responses received between two requests (e.g., `r3` before `r2`). `Rest-Chat-Ack-New`
  carries the ordered receipt delta for history construction, while `Rest-Chat-Ack-Base` provides a
  compact cumulative low-water mark for buffer release and failover detection.
- **In-order server commit.** The server commits and invokes the application in strict request-ID
  order so the application always sees a gap-free prefix. Out-of-order response arrival at the
  client occurs naturally from network/scheduling reordering of independent HTTP responses.
- **Frozen immutable requests.** Freezing `Seq`, `Ack-Base`, `Ack-New`, `Hash`, and body at
  generation time ensures retries are idempotent and guarantees Lemma 3.
- **Duplicate-after-ack (`Rest-Chat-No-Op`).** If a delayed duplicate arrives for a request whose
  response was already acknowledged and released from `resp_buffer`, the server replies `200 OK`
  with an empty body and `Rest-Chat-No-Op: 1`. The client has already received that response and
  ignores the duplicate safely.
- **Server failover.** Seamless failover builds directly on this protocol without changing the
  steady-state headers or client core algorithm; see [failover.md](failover.md).
