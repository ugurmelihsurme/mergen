/*
 * mo_rest_main.cpp — B-052: mo_rest_server entry point (glue only).
 *
 * Resolves the routing policy exactly like the demo's app_router.c (one
 * loader, mo_router_load_config, so server and demo cannot drift):
 *   --policy PATH  >  $MO_ROUTER_CONFIG  >  build-time default (absolute
 *   source-tree path, so the server works from any working directory).
 * A MISSING file keeps the defaults (loader contract, rc 0); a MALFORMED one
 * is a hard error here — an operator-facing service must not silently serve
 * a policy it could not parse (the demo keeps running; a server must not).
 *
 * The stats window: file value (reporting.stats_window_sec), overridable by
 * $MO_ROUTER_WINDOW_SEC (loader contract); 0 falls back to
 * MO_ROUTER_WINDOW_DEFAULT_SEC, the router's own default.
 *
 * CLI:  mo_rest_server [--port N] [--bind ADDR] [--policy PATH] [--help]
 * Env:  MO_ROUTER_CONFIG, MO_ROUTER_WINDOW_SEC (shared with the demo).
 * Signals: SIGINT/SIGTERM stop the listener gracefully (exit 0).
 */
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#include "cJSON.h"
#include "momaldds/mo_maldds.h"
#include "momaldds/mo_policy.h"
#include "momaldds/mo_router.h"
#include "mo_rest_core.h"
#include "mo_rest_server.h"

#ifndef MO_REST_DEFAULT_CONFIG
#define MO_REST_DEFAULT_CONFIG "config/mo_dds_router.json"
#endif

namespace {

mo_rest::server *g_server = nullptr;

void on_signal(int) {
  if (g_server) g_server->stop();
}

/* Serialize the loaded policy into the /v1/policy schema (docs/MO_REST.md).
 * Booleans are JSON true/false; a rule field of MO_POLICY_ANY (-1) is a
 * wildcard — serialized as-is, the schema documents it. */
std::string policy_to_json(const mo_policy_config_t &cfg,
                           const std::string &source) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "source", source.c_str());
  cJSON *b = cJSON_AddArrayToObject(o, "backends");
  for (size_t i = 0; i < cfg.n_backends; ++i) {
    cJSON *e = cJSON_CreateObject();
    cJSON_AddStringToObject(e, "name", cfg.backends[i].name);
    cJSON_AddBoolToObject(e, "enabled", cfg.backends[i].enabled != 0);
    cJSON_AddBoolToObject(e, "supports_qos3",
                          cfg.backends[i].supports_qos3 != 0);
    cJSON_AddItemToArray(b, e);
  }
  cJSON_AddNumberToObject(o, "size_threshold_bytes",
                          static_cast<double>(cfg.size_threshold_bytes));
  cJSON_AddStringToObject(o, "prefer_small", cfg.prefer_small);
  cJSON_AddStringToObject(o, "prefer_large", cfg.prefer_large);
  cJSON *r = cJSON_AddArrayToObject(o, "rules");
  for (size_t i = 0; i < cfg.n_rules; ++i) {
    cJSON *e = cJSON_CreateObject();
    cJSON_AddNumberToObject(e, "area", cfg.rules[i].area);
    cJSON_AddNumberToObject(e, "service", cfg.rules[i].service);
    cJSON_AddNumberToObject(e, "operation", cfg.rules[i].operation);
    cJSON_AddStringToObject(e, "backend", cfg.rules[i].backend);
    cJSON_AddStringToObject(e, "reason", cfg.rules[i].reason);
    cJSON_AddItemToArray(r, e);
  }
  cJSON_AddBoolToObject(o, "fallback_enabled", cfg.fallback_enabled != 0);
  cJSON_AddNumberToObject(o, "error_rate_threshold",
                          cfg.error_rate_threshold);
  char *s = cJSON_PrintUnformatted(o);
  std::string out = s ? s : "{}";
  std::free(s);
  cJSON_Delete(o);
  return out;
}

void usage(const char *prog) {
  std::printf(
      "usage: %s [--port N] [--bind ADDR] [--policy PATH] [--help]\n"
      "  --port N      listen port (default 8080)\n"
      "  --bind ADDR   bind address (default 127.0.0.1)\n"
      "  --policy PATH routing policy config (default: $MO_ROUTER_CONFIG,\n"
      "                else the build-time default)\n"
      "env: MO_ROUTER_CONFIG, MO_ROUTER_WINDOW_SEC (shared with the demo)\n",
      prog);
}

} /* namespace */

int main(int argc, char **argv) {
  int port = 8080;
  std::string bind_addr = "127.0.0.1";
  const char *policy_arg = nullptr;

  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--port") && i + 1 < argc) {
      port = std::atoi(argv[++i]);
    } else if (!std::strcmp(argv[i], "--bind") && i + 1 < argc) {
      bind_addr = argv[++i];
    } else if (!std::strcmp(argv[i], "--policy") && i + 1 < argc) {
      policy_arg = argv[++i];
    } else if (!std::strcmp(argv[i], "--help")) {
      usage(argv[0]);
      return 0;
    } else {
      std::fprintf(stderr, "mo_rest_server: bad argument: %s\n", argv[i]);
      usage(argv[0]);
      return 2;
    }
  }

  /* policy path: --policy > $MO_ROUTER_CONFIG > build-time default */
  const char *path = policy_arg;
  if (!path || !path[0]) path = std::getenv("MO_ROUTER_CONFIG");
  if (!path || !path[0]) path = MO_REST_DEFAULT_CONFIG;

  mo_policy_config_t cfg;
  mo_policy_config_default(&cfg);
  unsigned long long window = 0;
  char err[256] = "";
  err[0] = '\0';
  if (mo_router_load_config(path, &cfg, &window, err, sizeof err) != 0) {
    std::fprintf(stderr, "mo_rest_server: config '%s': %s\n", path,
                 err[0] ? err : "load failed");
    return 1; /* malformed config: refuse to serve a policy we cannot read */
  }
  if (!window) window = MO_ROUTER_WINDOW_DEFAULT_SEC;

  /* "source" tells an operator whether the policy came from a file or the
   * built-in defaults (a missing file is NOT an error — loader contract). */
  std::string source = path;
  if (std::FILE *f = std::fopen(path, "r")) {
    std::fclose(f);
  } else {
    source = "default (no config at " + std::string(path) + ")";
  }

  try {
    mo_rest::core core(MO_MALDDS_DEFAULT_MAX_SUBSCRIPTIONS,
                       static_cast<unsigned>(window));
    mo_rest::server srv(core, policy_to_json(cfg, source));
    g_server = &srv;
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    std::printf("mo_rest_server: listening on %s:%d (policy: %s, window: %llu s)\n",
                bind_addr.c_str(), port, source.c_str(), window);
    std::fflush(stdout);

    std::string lerr;
    if (!srv.listen(bind_addr, port, &lerr)) {
      std::fprintf(stderr, "mo_rest_server: %s\n", lerr.c_str());
      return 1;
    }
    g_server = nullptr;
    return 0; /* graceful stop (SIGINT/SIGTERM) */
  } catch (const std::exception &e) {
    std::fprintf(stderr, "mo_rest_server: %s\n", e.what());
    return 1;
  }
}