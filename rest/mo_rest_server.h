/*
 * mo_rest_server.h — B-052 (REQ-API-02): the HTTP layer over the REST core.
 *
 * Seam discipline (same as mo_policy vs its config adapter): this TU knows
 * NOTHING about queues or windows (the core owns them, tests/test_rest_core.cpp
 * pins them) and NOTHING about config files (main resolves them and hands the
 * serialized /v1/policy payload in). What lives here is the wire contract:
 * cpp-httplib routes, JSON request/response bodies, status mapping.
 *
 * Wire contract (docs/MO_REST.md is the operator-facing copy):
 *
 *   POST /v1/messages            body {"channel":str,"payload":str}
 *     200 {"status":"ok","channel":...} | 400 | 503 (table full)
 *   GET  /v1/streams/{topic}/poll?timeout_ms=N
 *     200 {"channel":...,"count":N,"messages":[...]} | 400 | 503
 *   GET  /v1/stats
 *     200 {"window_sec":N,"tx":N,"rx":N,"errors":N,
 *          "channels":[{"channel":...,"tx":N,"rx":N},...]}
 *   GET  /v1/policy
 *     200 <policy JSON, served verbatim>
 *
 * Threading: httplib runs one handler thread per connection; every core
 * method is mutex-guarded, so no further locking lives here. A long poll
 * parks ONE connection thread for up to timeout_ms — the REST contract
 * never parks a worker forever (core::poll clamps).
 */
#ifndef MO_REST_SERVER_H_INCLUDED
#define MO_REST_SERVER_H_INCLUDED

#include <string>

#include "mo_rest_core.h"

namespace mo_rest {

class server {
public:
  /* `policy_json` is the /v1/policy payload, serialized once at startup by
   * main (the policy config is not reloaded while running). Never empty:
   * main always has either the loaded config or the defaults. */
  server(core &c, std::string policy_json);
  ~server();

  server(const server &) = delete;
  server &operator=(const server &) = delete;

  /* Bind + listen until stop() (the signal path) ends it. Blocks for the
   * lifetime of the service. Returns false when the socket cannot be
   * bound (err explains; may be NULL). */
  bool listen(const std::string &bind_addr, int port, std::string *err);

  /* Wakes listen() from another thread (the SIGINT/SIGTERM handler in main).
   * httplib semantics: noexcept, safe to call while listen() blocks. */
  void stop() noexcept;

private:
  struct impl;
  impl *d_;
};

} /* namespace mo_rest */

#endif /* MO_REST_SERVER_H_INCLUDED */