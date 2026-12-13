/*
 * mo_rest_server.cpp — B-052 HTTP layer (cpp-httplib adapter).
 *
 * Routes map 1:1 onto the tested core (mo_rest_core.h); this TU adds only
 * wire concerns: JSON request/response bodies (cJSON — the vendored parser,
 * same discipline as maldds/mo_policy_config.c), status mapping, and the
 * httplib plumbing. Response schema is the contract in mo_rest_server.h and
 * docs/MO_REST.md; scripts/check_rest.sh is the live proof.
 *
 * Status mapping (facade status -> HTTP):
 *   MO_MALDDS_OK      -> 200
 *   MO_MALDDS_ERR_ARG -> 400 (empty channel, malformed body)
 *   MO_MALDDS_ERR_FULL-> 503 (channel table at capacity: retry later)
 *   anything else     -> 500
 * The error body carries mo_maldds_status_name() — the facade's stable
 * status strings, so a NiFi failure relationship can key on them.
 */
#include "mo_rest_server.h"

#include <httplib.h>
#include "cJSON.h"

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace mo_rest {

namespace {

/* cJSON object -> compact JSON string; the object is deleted here. */
std::string print_json(cJSON *o) {
  char *s = cJSON_PrintUnformatted(o);
  std::string out = s ? s : "{}";
  std::free(s);
  cJSON_Delete(o);
  return out;
}

void respond_json(httplib::Response &res, int status, const std::string &json) {
  res.status = status;
  res.set_content(json, "application/json");
}

void respond_error(httplib::Response &res, mo_maldds_status_t st) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "error", mo_maldds_status_name(st));
  int http = MO_MALDDS_ERR_ARG == st   ? 400
             : MO_MALDDS_ERR_FULL == st ? 503
                                        : 500;
  respond_json(res, http, print_json(o));
}

} /* namespace */

struct server::impl {
  explicit impl(core &c) : core_(c) {}
  core &core_;
  std::string policy_json_;
  std::unique_ptr<httplib::Server> srv_;
};

server::server(core &c, std::string policy_json)
    : d_(new impl(c)) {
  d_->policy_json_ = std::move(policy_json);
  d_->srv_ = std::make_unique<httplib::Server>();
  auto &s = *d_->srv_;

  /* POST /v1/messages — {"channel":str,"payload":str} -> enqueue + publish */
  s.Post("/v1/messages", [this](const httplib::Request &req,
                                httplib::Response &res) {
    cJSON *root = cJSON_Parse(req.body.c_str());
    if (!root) {
      cJSON *o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "error", "malformed JSON body");
      respond_json(res, 400, print_json(o));
      return;
    }
    cJSON *jc = cJSON_GetObjectItemCaseSensitive(root, "channel");
    cJSON *jp = cJSON_GetObjectItemCaseSensitive(root, "payload");
    if (!cJSON_IsString(jc) || !cJSON_IsString(jp)) {
      cJSON_Delete(root);
      cJSON *o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "error",
                               "channel and payload must be strings");
      respond_json(res, 400, print_json(o));
      return;
    }
    std::string channel = jc->valuestring;
    std::string payload = jp->valuestring;
    cJSON_Delete(root);

    mo_maldds_status_t st = d_->core_.post(channel, payload);
    if (st != MO_MALDDS_OK) {
      respond_error(res, st);
      return;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "status", "ok");
    cJSON_AddStringToObject(o, "channel", channel.c_str());
    respond_json(res, 200, print_json(o));
  });

  /* GET /v1/streams/{topic}/poll?timeout_ms=N — long-poll drain */
  s.Get(R"(/v1/streams/([^/]+)/poll)",
        [this](const httplib::Request &req, httplib::Response &res) {
          if (req.matches.size() < 2) { /* unreachable via the regex route */
            respond_error(res, MO_MALDDS_ERR_ARG);
            return;
          }
          const std::string topic = req.matches[1].str();
          int timeout_ms = 0;
          const std::string t = req.get_param_value("timeout_ms");
          if (!t.empty()) timeout_ms = std::atoi(t.c_str()); /* junk -> 0 */

          std::vector<std::string> msgs;
          const long n = d_->core_.poll(topic, timeout_ms, msgs);
          if (n < 0) {
            respond_error(res, static_cast<mo_maldds_status_t>(n));
            return;
          }
          cJSON *o = cJSON_CreateObject();
          cJSON_AddStringToObject(o, "channel", topic.c_str());
          cJSON_AddNumberToObject(o, "count", static_cast<double>(n));
          cJSON *arr = cJSON_AddArrayToObject(o, "messages");
          for (const std::string &m : msgs)
            cJSON_AddItemToArray(arr, cJSON_CreateString(m.c_str()));
          respond_json(res, 200, print_json(o));
        });

  /* GET /v1/stats — windowed counters snapshot */
  s.Get("/v1/stats",
        [this](const httplib::Request &, httplib::Response &res) {
          const rest_stats st = d_->core_.get_stats();
          cJSON *o = cJSON_CreateObject();
          cJSON_AddNumberToObject(o, "window_sec",
                                  static_cast<double>(st.window_sec));
          cJSON_AddNumberToObject(o, "tx", static_cast<double>(st.tx));
          cJSON_AddNumberToObject(o, "rx", static_cast<double>(st.rx));
          cJSON_AddNumberToObject(o, "errors",
                                  static_cast<double>(st.errors));
          cJSON *arr = cJSON_AddArrayToObject(o, "channels");
          for (const auto &ch : st.channels) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "channel", ch.first.c_str());
            cJSON_AddNumberToObject(e, "tx",
                                    static_cast<double>(ch.second.first));
            cJSON_AddNumberToObject(e, "rx",
                                    static_cast<double>(ch.second.second));
            cJSON_AddItemToArray(arr, e);
          }
          respond_json(res, 200, print_json(o));
        });

  /* GET /v1/policy — the startup policy config, serialized by main */
  s.Get("/v1/policy",
        [this](const httplib::Request &, httplib::Response &res) {
          respond_json(res, 200, d_->policy_json_);
        });
}

server::~server() {
  d_->srv_->stop(); /* unblock a concurrent listen() before the dtor chain */
  delete d_;
}

bool server::listen(const std::string &bind_addr, int port, std::string *err) {
  if (!d_->srv_->listen(bind_addr.c_str(), port)) {
    if (err)
      *err = "cannot listen on " + bind_addr + ":" + std::to_string(port);
    return false;
  }
  return true; /* only after stop() — httplib's listen() blocks */
}

void server::stop() noexcept { d_->srv_->stop(); }

} /* namespace mo_rest */