/*
 * test_rest_core.cpp — B-052 (REQ-API-02) contract tests for the REST
 * logic core (rest/mo_rest_core.h): channel registry + queues on the
 * frozen facade, long-poll drain, windowed stats. Pure logic per the
 * tests/CMakeLists.txt policy: no sockets, no transports, no sleeps (the
 * window clock is injectable; the wakeup test asserts no timing).
 */
#include <catch2/catch.hpp>

#include <atomic>
#include <thread>

#include "mo_rest_core.h"

namespace {

/* Injectable monotonic-µs clock for the window-expiry tests. */
unsigned long long g_fake_now = 0;
unsigned long long fake_clock_us() { return g_fake_now; }

} /* namespace */

TEST_CASE("post then poll returns the payloads in order", "[rest][core]") {
  mo_rest::core c;
  REQUIRE(c.post("telemetry", "alpha") == MO_MALDDS_OK);
  REQUIRE(c.post("telemetry", "beta") == MO_MALDDS_OK);
  REQUIRE(c.post("telemetry", "gamma") == MO_MALDDS_OK);

  std::vector<std::string> out;
  REQUIRE(c.poll("telemetry", 0, out) == 3);
  REQUIRE(out.size() == 3);
  REQUIRE(out[0] == "alpha");
  REQUIRE(out[1] == "beta");
  REQUIRE(out[2] == "gamma");

  /* drained: a second poll comes back empty without waiting */
  std::vector<std::string> out2;
  REQUIRE(c.poll("telemetry", 0, out2) == 0);
  REQUIRE(out2.empty());
}

TEST_CASE("poll on an unknown channel lazily creates it and waits nothing",
          "[rest][core]") {
  mo_rest::core c;
  std::vector<std::string> out;
  REQUIRE(c.poll("never-seen", 0, out) == 0);
  /* the channel now exists: a post reaches it */
  REQUIRE(c.post("never-seen", "hello") == MO_MALDDS_OK);
  REQUIRE(c.poll("never-seen", 0, out) == 1);
  REQUIRE(out[0] == "hello");
}

TEST_CASE("empty channel is a validation error on both paths",
          "[rest][core]") {
  mo_rest::core c;
  REQUIRE(c.post("", "payload") == MO_MALDDS_ERR_ARG);
  std::vector<std::string> out;
  REQUIRE(c.poll("", 0, out) < 0);
}

TEST_CASE("channel table capacity is enforced", "[rest][core]") {
  mo_rest::core c(2 /* max_channels */);
  REQUIRE(c.post("ch1", "x") == MO_MALDDS_OK);
  REQUIRE(c.post("ch2", "x") == MO_MALDDS_OK);
  REQUIRE(c.post("ch3", "x") == MO_MALDDS_ERR_FULL);
  /* re-posting an existing channel is fine (no duplicate subscription) */
  REQUIRE(c.post("ch1", "y") == MO_MALDDS_OK);
  std::vector<std::string> out;
  REQUIRE(c.poll("ch3", 0, out) < 0); /* still full on the poll path */
}

TEST_CASE("stats count tx / rx / errors and per-channel pairs",
          "[rest][core]") {
  mo_rest::core c(16, 60);
  REQUIRE(c.post("a", "1") == MO_MALDDS_OK);
  REQUIRE(c.post("a", "2") == MO_MALDDS_OK);
  REQUIRE(c.post("b", "3") == MO_MALDDS_OK);
  REQUIRE(c.post("", "bad") == MO_MALDDS_ERR_ARG); /* counted as error */

  std::vector<std::string> out;
  REQUIRE(c.poll("a", 0, out) == 2);
  REQUIRE(c.poll("b", 0, out) == 1);

  mo_rest::rest_stats s = c.get_stats();
  REQUIRE(s.window_sec == 60);
  REQUIRE(s.tx == 3);
  REQUIRE(s.rx == 3);
  REQUIRE(s.errors == 1);
  REQUIRE(s.channels.size() == 2);
  /* sorted by channel name */
  REQUIRE(s.channels[0].first == "a");
  REQUIRE(s.channels[0].second.first == 2 /* tx */);
  REQUIRE(s.channels[0].second.second == 2 /* rx */);
  REQUIRE(s.channels[1].first == "b");
  REQUIRE(s.channels[1].second.first == 1);
  REQUIRE(s.channels[1].second.second == 1);
}

TEST_CASE("window expiry reports the closed window once, then restarts",
          "[rest][core]") {
  g_fake_now = 0;
  mo_rest::core c(16, 10 /* seconds */, fake_clock_us);

  REQUIRE(c.post("t", "x") == MO_MALDDS_OK);
  REQUIRE(c.get_stats().tx == 1); /* window opened by the post */

  /* advance past the window: the next snapshot is the CLOSED window */
  g_fake_now += 11ULL * 1000ULL * 1000ULL;
  mo_rest::rest_stats closed = c.get_stats();
  REQUIRE(closed.tx == 1);
  REQUIRE(closed.rx == 0);

  /* counters restarted: a fresh stats call sees nothing */
  REQUIRE(c.get_stats().tx == 0);

  /* window_sec == 0 disables expiry entirely */
  g_fake_now = 0;
  mo_rest::core c2(16, 0, fake_clock_us);
  REQUIRE(c2.post("t", "x") == MO_MALDDS_OK);
  g_fake_now += 100000ULL * 1000ULL * 1000ULL; /* 100000 s */
  REQUIRE(c2.get_stats().tx == 1);
}

TEST_CASE("long-poll wakes on a concurrent post (no timing asserted)",
          "[rest][core]") {
  mo_rest::core c;
  std::atomic<bool> go{false};
  std::thread writer([&c, &go] {
    while (!go.load()) {
      /* spin without sleeping: the test policy bans sleeps, not spins */
    }
    c.post("race", "concurrent");
  });
  /* A fatal REQUIRE must not leave `writer` joinable (its destructor would
   * terminate the process and mask the real failure with a SIGABRT). */
  struct joiner {
    std::thread &t;
    ~joiner() {
      if (t.joinable()) t.join();
    }
  } guard{writer};
  go.store(true);
  std::vector<std::string> out;
  /* generous timeout: whichever side wins the race, the message must arrive */
  REQUIRE(c.poll("race", 2000, out) == 1);
  REQUIRE(out[0] == "concurrent");
  writer.join();
}