// bidi_rpc core — wire message model (transport-agnostic).
//
// These structs are what a transport (an in-process simulated network, or a
// real HTTP client/server) moves between the client and server. The bidi_rpc
// metadata travels as HTTP headers:
//   Request : Bidi-Rpc-Seq, Bidi-Rpc-Ack-Base, Bidi-Rpc-Ack-New,
//             Bidi-Rpc-Hash(optional)
//   Response: Bidi-Rpc-Seq(echo), Bidi-Rpc-Hash(optional)
// The application payload is an opaque string (JSON in the reference app).
#ifndef BIDI_RPC_MESSAGE_H
#define BIDI_RPC_MESSAGE_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bidi_rpc {

using Seq = std::uint64_t;
using Hash = std::uint64_t;  // rolling history hash (see bidi_rpc_history.h)

// A bidi_rpc request (an HTTP POST carrying the headers above + a body).
struct Request {
  Seq seq = 0;                 // Bidi-Rpc-Seq: contiguous, monotonic request id
  Seq ack_base = 1;            // Bidi-Rpc-Ack-Base: all responses < ack_base received
  std::vector<Seq> ack_new;    // Bidi-Rpc-Ack-New: responses received since the
                               //   previous request, in receipt order
  std::optional<Hash> hash;    // Bidi-Rpc-Hash: optional, verification only
  std::string payload;         // request body (opaque to bidi_rpc)
};

// A bidi_rpc response (the HTTP response to a request's POST).
struct Response {
  Seq seq = 0;                 // Bidi-Rpc-Seq: echoes the request id answered
  std::optional<Hash> hash;    // Bidi-Rpc-Hash: optional, verification only
  std::string payload;         // response body (opaque to bidi_rpc)
  bool no_op = false;          // true => acknowledgement-only reply (empty body)
                               //   sent when a duplicate request arrives after
                               //   its response was already released
  bool recover = false;        // true => a recovery signal (a 503): the client
                               //   should replay its committed history
  std::size_t recover_from = 0;  //   from this event index (meaningful only when
                               //   recover==true)
};

}  // namespace bidi_rpc

#endif  // BIDI_RPC_MESSAGE_H
