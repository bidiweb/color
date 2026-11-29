// bidi_rpc as a net_http request interceptor: a reusable, framework-level
// library that makes an ordinary (stateless) net_http endpoint speak bidi_rpc,
// transparent to the application handler.
//
// Registered as a pre-handler RequestInterceptor. For each incoming request it
// parses the bidi_rpc headers, drives the transport-agnostic server core, and
// completes the HTTP responses for whichever requests the core commits. A
// request that arrives ahead of a gap is *held* (its response deferred) until
// the gap fills — so the response is produced strictly in conversation order,
// exactly as the core requires. The core is not thread-safe, so all access is
// serialized under a mutex; holding request objects until a later request
// completes them is the net_http async-reply pattern.
//
// Failover: the interceptor can restore its core from a checkpoint file on
// startup and rewrite it periodically. When the core reports it is missing
// history, the interceptor replies 503 with a Bidi-Rpc-Recover header; the
// client answers with a replay request (Bidi-Rpc-Replay header + JSON body),
// which the interceptor ingests to rebuild.
#ifndef BIDI_RPC_INTERCEPTOR_H
#define BIDI_RPC_INTERCEPTOR_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "bidi_rpc_server.h"
#include "net_http/server/public/httpserver_interface.h"
#include "net_http/server/public/server_request_interface.h"

namespace bidi_rpc {

class BidiRpcInterceptor {
 public:
  // Reports each committed request/response so a demo can print the exchange.
  using EventFn = std::function<void(Seq seq, const std::string& payload)>;

  // `app` is the application logic, invoked in committed order (transparent to
  // bidi_rpc). `set_hash` echoes the optional verification hash in responses.
  // If `checkpoint_path` is non-empty, the core is restored from that file on
  // startup (when present) and rewritten every `checkpoint_every` commits.
  BidiRpcInterceptor(BidiRpcServer::AppFn app, bool set_hash = false,
                     std::string checkpoint_path = "",
                     std::size_t checkpoint_every = 16);

  // Register this interceptor for `uri` on `server`. A no-op fallback handler is
  // also registered so the path is dispatchable; the interceptor returns kExit
  // so the handler never actually runs.
  void Register(net_http::HTTPServerInterface* server, const std::string& uri);

  void on_committed(EventFn fn) { on_committed_ = std::move(fn); }
  void on_hash_mismatch(BidiRpcServer::HashMismatchFn fn) {
    core_->on_hash_mismatch(std::move(fn));
  }

  // Whether a checkpoint was loaded at construction (for the demo banner).
  bool restored() const { return restored_; }
  Seq committed_upto() const { return core_->committed_upto(); }

 private:
  net_http::InterceptResult OnRequest(net_http::ServerRequestInterface* req);
  net_http::InterceptResult OnReplay(net_http::ServerRequestInterface* req);
  static Request Parse(net_http::ServerRequestInterface* req);
  static std::string ReadBody(net_http::ServerRequestInterface* req);
  void Complete(net_http::ServerRequestInterface* req, const Response& resp);
  void MaybeCheckpoint(std::size_t committed);  // caller holds mu_
  void WriteCheckpoint();                        // caller holds mu_

  std::mutex mu_;
  std::unique_ptr<BidiRpcServer> core_;  // guarded by mu_
  bool set_hash_;
  std::string checkpoint_path_;
  std::size_t checkpoint_every_;
  std::size_t commits_since_ckpt_ = 0;  // guarded by mu_
  bool restored_ = false;
  EventFn on_committed_;
  // Requests whose HTTP reply is still pending, keyed by seq (guarded by mu_).
  std::unordered_map<Seq, net_http::ServerRequestInterface*> pending_;
};

}  // namespace bidi_rpc

#endif  // BIDI_RPC_INTERCEPTOR_H
