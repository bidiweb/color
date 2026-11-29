// rest_chat core — wire message model (transport-agnostic).
//
// These structs are what a transport (an in-process simulated network, or a
// real HTTP client/server) moves between the client and server. The protocol
// metadata travels as HTTP headers:
//   Request : Rest-Chat-Seq, Rest-Chat-Ack-Base, Rest-Chat-Ack-New,
//             Rest-Chat-Hash(optional)
//   Response: Rest-Chat-Seq(echo), Rest-Chat-Hash(optional)
// The application payload is an opaque string (JSON in the reference app).
#ifndef COLOR_REST_CHAT_MESSAGE_H
#define COLOR_REST_CHAT_MESSAGE_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace color::rest_chat {

using Seq = std::uint64_t;
using Hash = std::uint64_t;  // rolling history hash (see history.h)

// A rest_chat request (an HTTP POST carrying the headers above + a body).
struct Request {
  Seq seq = 0;                 // Rest-Chat-Seq: contiguous, monotonic request id
  Seq ack_base = 1;            // Rest-Chat-Ack-Base: all responses < ack_base received
  std::vector<Seq> ack_new;    // Rest-Chat-Ack-New: responses received since the
                               //   previous request, in receipt order
  std::optional<Hash> hash;    // Rest-Chat-Hash: optional, verification only
  std::string payload;         // request body (opaque to the protocol)
};

// A rest_chat response (the HTTP response to a request's POST).
struct Response {
  Seq seq = 0;                 // Rest-Chat-Seq: echoes the request id answered
  std::optional<Hash> hash;    // Rest-Chat-Hash: optional, verification only
  std::string payload;         // response body (opaque to the protocol)
  bool no_op = false;          // true => acknowledgement-only reply (empty body)
                               //   sent when a duplicate request arrives after
                               //   its response was already released
  bool recover = false;        // true => a recovery signal (a 503): the client
                               //   should replay its committed history
  std::size_t recover_from = 0;  //   from this event index (meaningful only when
                               //   recover==true)
};

}  // namespace color::rest_chat

#endif  // COLOR_REST_CHAT_MESSAGE_H
