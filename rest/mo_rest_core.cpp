/*
 * mo_rest_core.cpp — B-052 REST logic core.
 *
 * SLICE B STATUS: red stub — the API and the struct layout exist so the
 * contract tests (tests/test_rest_core.cpp) compile and FAIL for the right
 * reason (nothing is implemented yet). The real implementation lands in the
 * green slice: facade ownership, channel registry + queues, long-poll
 * condvar, windowed counters.
 */
#include "mo_rest_core.h"

namespace mo_rest {

struct core::impl {
  /* filled in by the green slice */
};

static unsigned long long default_clock_us() { return 0; /* TODO green */ }

core::core(size_t max_channels, unsigned window_sec,
           unsigned long long (*clock_us)(void)) {
  (void)max_channels;
  (void)window_sec;
  (void)clock_us;
  d_ = new impl();
}

core::~core() { delete d_; }

mo_maldds_status_t core::post(const std::string &channel,
                              const std::string &payload) {
  (void)channel;
  (void)payload;
  return MO_MALDDS_ERR_STATE; /* TODO green: real dispatch */
}

long core::poll(const std::string &channel, int timeout_ms,
                std::vector<std::string> &out) {
  (void)channel;
  (void)timeout_ms;
  (void)out;
  return 0; /* TODO green: real drain */
}

rest_stats core::get_stats() {
  rest_stats s{};
  s.window_sec = 0; /* TODO green: real window */
  return s;
}

} /* namespace mo_rest */