/*
 * mo_rest_core.h — B-052 (REQ-API-02): the REST server's pure logic core.
 *
 * Deep-module seam, same discipline as mo_policy (pure decision engine) vs
 * its config adapter: this TU knows NOTHING about HTTP (httplib lives in
 * mo_rest_server.cpp) and nothing about config files (the caller resolves
 * the window with mo_router_load_config and passes the number in). What
 * remains is testable pure logic: a channel registry with per-channel
 * message queues on top of the frozen facade (mo_maldds.h), the long-poll
 * drain semantics, and the windowed stats counters behind /v1/stats.
 *
 * Thread-safety: EVERY public method is safe to call concurrently (the
 * httplib server runs one thread per connection). One mutex guards the
 * facade handle, the channel table and the counters; the condition variable
 * implements the long-poll wait.
 *
 * Unit-testable per tests/CMakeLists.txt policy: no sockets, no transports,
 * no sleeps (the window clock is injectable; the long-poll wakeup test uses
 * a real second thread but asserts no timing).
 */
#ifndef MO_REST_CORE_H_INCLUDED
#define MO_REST_CORE_H_INCLUDED

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "momaldds/mo_maldds.h"

namespace mo_rest {

/* One snapshot of the /v1/stats window. Field names mirror the router's
 * mo.routing.stats record (window_sec/tx/rx/errors) so the two report the
 * same schema (PLAN Decisions #3); the router-only fields (backend, p50/p99,
 * fallback_events) do not exist at this layer — the facade core carries no
 * transport yet (docs/MO_REST.md records this honestly). */
struct rest_stats {
  unsigned window_sec;
  unsigned long long tx;     /* posts accepted (facade MO_MALDDS_OK)      */
  unsigned long long rx;     /* messages drained by poll (handed out)     */
  unsigned long long errors; /* post/poll calls that returned a negative  */
                             /* facade status (validation, table full)    */
  /* Per-channel (tx, rx) pairs, sorted by channel name (deterministic
   * JSON output). Only channels seen since the window opened. */
  std::vector<std::pair<std::string,
                        std::pair<unsigned long long, unsigned long long>>>
      channels;
};

class core {
public:
  /* `max_channels` caps the facade subscription table (REST channels map
   * 1:1 onto facade channels). `window_sec` is the stats window (seconds;
   * 0 disables expiry — counters then accumulate forever). `clock_us`
   * returns CLOCK_MONOTONIC microseconds; inject a fake in tests. */
  explicit core(size_t max_channels = MO_MALDDS_DEFAULT_MAX_SUBSCRIPTIONS,
                unsigned window_sec = 60,
                unsigned long long (*clock_us)(void) = nullptr);
  ~core();

  core(const core &) = delete;
  core &operator=(const core &) = delete;

  /* POST /v1/messages — ensure the channel's queue exists (lazy subscribe),
   * then publish `payload`. MO_MALDDS_OK on success; MO_MALDDS_ERR_ARG for
   * an empty channel; MO_MALDDS_ERR_FULL when the channel table is at
   * capacity. A publish without a remote reader is NOT an error (facade
   * semantics: local delivery only until the slice-2 transport glue). */
  mo_maldds_status_t post(const std::string &channel,
                          const std::string &payload);

  /* GET /v1/streams/{topic}/poll — ensure the channel's queue exists, wait
   * up to `timeout_ms` for the FIRST message (timeout_ms <= 0 does not
   * wait; a negative value is clamped to 0 — the REST contract, unlike the
   * facade's indefinite wait, never parks a worker thread forever), then
   * drain everything available into `out` (append). Returns the number of
   * messages drained (>= 0), or a negative facade status (ERR_ARG /
   * ERR_FULL). */
  long poll(const std::string &channel, int timeout_ms,
            std::vector<std::string> &out);

  /* GET /v1/stats — snapshot of the current window. When the window has
   * expired at call time, the snapshot is the CLOSED window's numbers and
   * the counters restart (same discipline as the router's window tick:
   * a closed window is reported once, then forgotten). */
  rest_stats get_stats();

private:
  struct impl;
  impl *d_;

  /* pimpl helpers: they touch impl directly, so they are members */
  static mo_maldds_status_t ensure_channel(impl *d,
                                           const std::string &channel);
  static void open_window(impl *d);
  static rest_stats snapshot(impl *d);
};

} /* namespace mo_rest */

#endif /* MO_REST_CORE_H_INCLUDED */