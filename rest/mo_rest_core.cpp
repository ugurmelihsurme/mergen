/*
 * mo_rest_core.cpp — B-052 REST logic core (green implementation).
 *
 * Design (rest/mo_rest_core.h):
 *  - One facade handle (mo_maldds_init with max_subscriptions = max_channels)
 *    owns the channel table; REST channels map 1:1 onto facade channels, so
 *    the capacity error (MO_MALDDS_ERR_FULL) comes from the facade itself.
 *  - Each channel has a queue; the facade subscription callback enqueues the
 *    published payload, so post -> publish -> dispatch -> queue is ONE path
 *    through the frozen facade (the callback is the delivery site).
 *  - Locking: one mutex guards handle + queues + counters (httplib runs one
 *    thread per connection). The enqueue callback runs synchronously inside
 *    mo_maldds_publish, which post() calls WITH the mutex held — so the
 *    callback must NOT lock (the mutex is not recursive). Documented at the
 *    callback.
 *  - Long poll: condvar wait with a deadline from the injectable clock;
 *    timeout_ms <= 0 never parks a worker thread (REST contract).
 *  - Stats window: the first counted event opens the window; get_stats
 *    detects expiry (report-once discipline, like the router's window tick —
 *    but closing happens in the observer, so an unobserved expiry never
 *    loses counts). window_sec == 0 disables expiry.
 */
#include "mo_rest_core.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <stdexcept>

namespace mo_rest {

/* Facade delivery site: enqueues one published payload. Runs synchronously
 * inside mo_maldds_publish while core::post() holds impl::mu — must not
 * lock, and `user` (a std::map node value) stays valid: channels are never
 * erased and std::map never moves nodes. */
static void enqueue_cb(void *user, const char *channel, const uint8_t *data,
                       size_t size) {
  (void)channel;
  auto *q = static_cast<std::vector<std::string> *>(user);
  q->emplace_back(reinterpret_cast<const char *>(data), size);
}

struct core::impl {
  mo_maldds_t *h = nullptr;
  unsigned window_sec = 60;
  unsigned long long (*clock_us)(void) = nullptr;

  mutable std::mutex mu;
  std::condition_variable cv;

  /* channel -> FIFO of published payloads (the long-poll drain source) */
  std::map<std::string, std::vector<std::string>> queues;

  /* windowed counters (window_sec == 0 -> no expiry, accumulate forever) */
  bool window_open = false;
  unsigned long long window_start_us = 0;
  unsigned long long tx = 0, rx = 0, errors = 0;
  std::map<std::string, std::pair<unsigned long long, unsigned long long>>
      ch_stats; /* channel -> (tx, rx), only channels seen this window */
};

static unsigned long long default_clock_us() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

core::core(size_t max_channels, unsigned window_sec,
           unsigned long long (*clock_us)(void))
    : d_(new impl()) {
  d_->window_sec = window_sec;
  d_->clock_us = clock_us ? clock_us : default_clock_us;
  mo_maldds_config_t cfg;
  cfg.backend = nullptr; /* default backend; availability is the glue's job */
  cfg.endpoint = nullptr;
  cfg.node_id = nullptr;
  cfg.max_subscriptions = max_channels; /* REST channels map 1:1 */
  cfg.max_handlers = 0;                 /* facade default */
  d_->h = mo_maldds_init(&cfg);
  if (!d_->h) throw std::runtime_error("mo_maldds_init failed");
}

core::~core() {
  mo_maldds_destroy(d_->h);
  delete d_;
}

/* Ensure the channel exists: lazy facade subscribe (callback = enqueue).
 * Caller holds d_->mu. Returns MO_MALDDS_OK or the facade's error (a failed
 * subscribe leaves no half-created channel behind). */
mo_maldds_status_t core::ensure_channel(core::impl *d,
                                        const std::string &channel) {
  auto it = d->queues.find(channel);
  if (it != d->queues.end()) return MO_MALDDS_OK;
  it = d->queues.emplace(channel, std::vector<std::string>()).first;
  mo_maldds_status_t st =
      mo_maldds_subscribe(d->h, channel.c_str(), enqueue_cb, &it->second);
  if (st != MO_MALDDS_OK) d->queues.erase(it);
  return st;
}

/* The first counted event of a window opens it. Caller holds d_->mu. */
void core::open_window(core::impl *d) {
  if (!d->window_open) {
    d->window_open = true;
    d->window_start_us = d->clock_us();
  }
}

/* Caller holds d_->mu. */
rest_stats core::snapshot(core::impl *d) {
  rest_stats s{};
  s.window_sec = d->window_sec;
  s.tx = d->tx;
  s.rx = d->rx;
  s.errors = d->errors;
  s.channels.reserve(d->ch_stats.size());
  for (const auto &kv : d->ch_stats) s.channels.emplace_back(kv);
  return s;
}

mo_maldds_status_t core::post(const std::string &channel,
                              const std::string &payload) {
  std::lock_guard<std::mutex> lk(d_->mu);
  if (channel.empty()) {
    ++d_->errors;
    open_window(d_);
    return MO_MALDDS_ERR_ARG;
  }
  mo_maldds_status_t st = ensure_channel(d_, channel);
  if (st != MO_MALDDS_OK) {
    ++d_->errors;
    open_window(d_);
    return st;
  }
  /* publish dispatches synchronously to enqueue_cb (queue grows under our
   * lock — the callback must not lock, see its comment). */
  st = mo_maldds_publish(d_->h, channel.c_str(),
                         reinterpret_cast<const uint8_t *>(payload.data()),
                         payload.size());
  if (st != MO_MALDDS_OK) {
    ++d_->errors;
    open_window(d_);
    return st;
  }
  ++d_->tx;
  ++d_->ch_stats[channel].first;
  open_window(d_);
  d_->cv.notify_all(); /* wake long-pollers of this channel */
  return MO_MALDDS_OK;
}

long core::poll(const std::string &channel, int timeout_ms,
                std::vector<std::string> &out) {
  std::unique_lock<std::mutex> lk(d_->mu);
  if (channel.empty()) {
    ++d_->errors;
    open_window(d_);
    return MO_MALDDS_ERR_ARG;
  }
  mo_maldds_status_t st = ensure_channel(d_, channel);
  if (st != MO_MALDDS_OK) {
    ++d_->errors;
    open_window(d_);
    return st;
  }
  std::vector<std::string> &q = d_->queues[channel];
  if (timeout_ms > 0) {
    /* wait for the FIRST message, then drain everything available; the
     * deadline uses the injectable clock, the wait itself is real time. */
    unsigned long long deadline =
        d_->clock_us() + (unsigned long long)timeout_ms * 1000ULL;
    while (q.empty()) {
      unsigned long long now = d_->clock_us();
      if (now >= deadline) break;
      d_->cv.wait_for(lk, std::chrono::microseconds(deadline - now));
    }
  }
  long drained = 0;
  if (!q.empty()) {
    drained = static_cast<long>(q.size());
    for (std::string &m : q) out.push_back(std::move(m));
    q.clear();
  }
  d_->rx += static_cast<unsigned long long>(drained);
  if (drained > 0) {
    d_->ch_stats[channel].second += static_cast<unsigned long long>(drained);
    open_window(d_);
  }
  return drained;
}

rest_stats core::get_stats() {
  std::lock_guard<std::mutex> lk(d_->mu);
  if (d_->window_open && d_->window_sec > 0) {
    unsigned long long now = d_->clock_us();
    if (now - d_->window_start_us >=
        (unsigned long long)d_->window_sec * 1000000ULL) {
      /* the window closed unobserved: report it once, then forget */
      rest_stats s = snapshot(d_);
      d_->tx = d_->rx = d_->errors = 0;
      d_->ch_stats.clear();
      d_->window_open = false;
      return s;
    }
  }
  return snapshot(d_);
}

} /* namespace mo_rest */