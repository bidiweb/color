# `rest_chat` Demo

Runnable programs that drive a real `rest_chat` conversation over HTTP (`libcurl` client ↔
`google/net_http` server) on one machine. The client injects request/response drops and retransmits;
with `--hash` enabled, both sides cross-check their history and a clean run reports
`hash mismatches=0`.

```text
demo/src/client_main.cc  -> rest_chat_client  (libcurl, links rest_chat_http_client)
demo/src/server_main.cc  -> rest_chat_server  (net_http, links rest_chat_interceptor)
```

## Prerequisites (Debian/Ubuntu)

```sh
sudo apt-get update
sudo apt-get install -y git cmake g++ pkg-config \
    libcurl4-openssl-dev libevent-dev zlib1g-dev
```

`git` is needed at configure time: CMake FetchContent pulls `google/net_http` and Abseil.
**CMake only — no Bazel required.**

## Get the Source

```sh
git clone https://github.com/bidiweb/color.git
cd color/rest_chat
```

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The programs are built at `build/demo/src/rest_chat_client` and `build/demo/src/rest_chat_server`.
(`rest_chat_client` builds when `libcurl` is found; `rest_chat_server` builds when `libevent` is
found.)

## Run (Same Machine, Two Terminals)

```sh
# Terminal 1 — server (one process == one conversation).
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash

# Terminal 2 — client dropping ~30% of requests and responses.
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 30 --interval-ms 1000 --drop 0.3 --drop-resp 0.3 --hash
```

The server prints a `[commit]` line per request as it commits in order; the client prints each
delivered reply and every retransmitted attempt. Despite drops, the conversation advances in order
and finishes with `hash mismatches=0`.

With higher concurrency (exercises out-of-order arrival and in-order server commit):

```sh
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 40 --parallel 4 --interval-ms 20 --drop 0.4 --drop-resp 0.4 --hash
```

## Failover Demo (Kill and Restart the Server)

Give the server a checkpoint file so it periodically persists its state and restores from it on
startup. Kill the server mid-conversation and restart it on the same port — the client continues
seamlessly:

```sh
# Terminal 1 — server checkpointing every 5 commits.
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash \
    --checkpoint /tmp/rest_chat.ckpt --checkpoint-every 5

# Terminal 2 — longer client run so you have time to kill the server.
./build/demo/src/rest_chat_client --url http://127.0.0.1:8080/rest_chat \
    --count 100 --interval-ms 200 --drop 0.2 --drop-resp 0.2 --hash

# Terminal 1 — Ctrl-C (or `kill -9`) the server, then restart with the same command:
./build/demo/src/rest_chat_server --port 8080 --uri /rest_chat --hash \
    --checkpoint /tmp/rest_chat.ckpt --checkpoint-every 5
```

On restart the server prints `restored from checkpoint … (committed_upto=N)`. The client prints a
`[recover] … replayed K history events` line as it replays the lagged tail, and the conversation
finishes with `hash mismatches=0`. The client invocation is identical to the non-failover demo.

## Options

**`rest_chat_server`** — `--port` (`8080`), `--threads` (`4`), `--uri` (`/rest_chat`), `--hash`,
`--quiet`, `--checkpoint FILE`, `--checkpoint-every N` (`16`).

**`rest_chat_client`** — `--url` (`http://127.0.0.1:8080/rest_chat`), `--count` (`20`),
`--interval-ms` (`1000`), `--parallel` (`1`), `--drop` (`0.3`), `--drop-resp` (`0.3`), `--seed`
(`1`), `--hash`, `--quiet`. Failover recovery (`503`/replay) is automatic and requires no flag.

## Notes

- **One server process is one conversation.** A fresh client restarts its sequence at `1`, so
  pointing a new client at an already-used server makes its early requests look like duplicate
  retries of the previous conversation (producing hash mismatches). Start a fresh server (and clear
  any old checkpoint file) per client run — whereas a *restarted* server reloading its checkpoint
  continues the same conversation for failover.
