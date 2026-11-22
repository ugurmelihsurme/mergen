/*
 * mo_policy_config — config file adapter for the policy engine (B-041).
 *
 * Turns config/mo_dds_router.json text into a mo_policy_config_t. This file is
 * the ONLY place that knows cJSON exists: the decision logic (mo_policy.c) and
 * its tests never see JSON, so swapping the parser cannot change a routing
 * decision.
 *
 * Strictness is deliberate and asymmetric:
 *   - unknown keys are ignored (a newer config must still load), but
 *   - known keys with the wrong type, rules pointing at undeclared backends
 *     and overflowing tables are load-time errors with the offending key in
 *     the message. A router that silently loads half a policy routes traffic
 *     nobody asked for.
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_policy.h"

#include "cJSON.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A router config is a few hundred bytes; anything near this size is a wrong
 * path (say, a core dump), and reading it would only delay the error. */
#define MO_POLICY_FILE_MAX (256u * 1024u)

/* Writes the explanation and returns -1, so every check reads `return fail()`. */
static int fail(char *err, size_t errlen, const char *fmt, ...) {
  va_list ap;
  if (err && errlen) {
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
  }
  return -1;
}

static int copy_field(char *dst, size_t cap, const char *src) {
  if (strlen(src) >= cap)
    return -1;
  snprintf(dst, cap, "%s", src);
  return 0;
}

/* NULL (JSON null) or absent means "keep the default"; anything but the
 * expected type is an error naming the key. */
static const cJSON *opt(const cJSON *obj, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  return cJSON_IsNull(v) ? NULL : v;
}

static int get_bool(const cJSON *obj, const char *key, int *out, char *err,
                    size_t errlen, const char *where) {
  const cJSON *v = opt(obj, key);
  if (!v)
    return 0;
  if (!cJSON_IsBool(v))
    return fail(err, errlen, "%s.%s: expected true/false", where, key);
  *out = cJSON_IsTrue(v);
  return 0;
}

/* Positive, integral number only: 8192 yes, "8k" and 8.5 no. */
static int get_count(const cJSON *obj, const char *key, size_t *out, char *err,
                     size_t errlen, const char *where) {
  const cJSON *v = opt(obj, key);
  double d;
  if (!v)
    return 0;
  if (!cJSON_IsNumber(v))
    return fail(err, errlen, "%s.%s: expected a number", where, key);
  d = cJSON_GetNumberValue(v);
  if (d <= 0 || d != (double)(unsigned long long)d)
    return fail(err, errlen, "%s.%s: expected a positive whole number", where,
                key);
  *out = (size_t)d;
  return 0;
}

/* Any integer (including negatives / MO_POLICY_ANY as -1). */
static int get_int(const cJSON *obj, const char *key, int *out, char *err,
                   size_t errlen, const char *where) {
  const cJSON *v = opt(obj, key);
  double d;
  if (!v)
    return 0;
  if (!cJSON_IsNumber(v))
    return fail(err, errlen, "%s.%s: expected a number", where, key);
  d = cJSON_GetNumberValue(v);
  if (d != (double)(long long)d)
    return fail(err, errlen, "%s.%s: expected a whole number", where, key);
  *out = (int)(long long)d;
  return 0;
}

static int get_name(const cJSON *obj, const char *key, char *out, size_t cap,
                    char *err, size_t errlen, const char *where) {
  const cJSON *v = opt(obj, key);
  if (!v)
    return 0;
  if (!cJSON_IsString(v) || !cJSON_GetStringValue(v))
    return fail(err, errlen, "%s.%s: expected a name", where, key);
  if (copy_field(out, cap, cJSON_GetStringValue(v)) != 0)
    return fail(err, errlen, "%s.%s: name longer than %d characters", where,
                key, (int)cap - 1);
  return 0;
}

/* --- sections, parsed in dependency order (rules name backends) ---------- */

static int parse_backends(const cJSON *root, mo_policy_config_t *tmp,
                          char *err, size_t errlen) {
  const cJSON *obj = cJSON_GetObjectItemCaseSensitive(root, "backends");
  const cJSON *child;

  if (!obj)
    return 0;
  if (!cJSON_IsObject(obj))
    return fail(err, errlen, "backends: expected an object of backends");
  /* A backends section in the file REPLACES the default table: the file is
   * the authority on what exists. Without this reset a file declaring only
   * cyclone would silently keep fastdds and zmq routable. */
  tmp->n_backends = 0;
  cJSON_ArrayForEach(child, obj) {
    mo_policy_backend_t *be;
    if (tmp->n_backends >= MO_POLICY_BACKENDS_MAX)
      return fail(err, errlen, "backends: more than %d entries",
                  MO_POLICY_BACKENDS_MAX);
    if (strlen(child->string) >= MO_POLICY_NAME_MAX)
      return fail(err, errlen, "backends.%s: name longer than %d characters",
                  child->string, MO_POLICY_NAME_MAX - 1);
    if (!cJSON_IsObject(child))
      return fail(err, errlen, "backends.%s: expected an object", child->string);
    if (mo_policy_backend_find(tmp, child->string) >= 0)
      return fail(err, errlen, "backends.%s: declared twice", child->string);
    be = &tmp->backends[tmp->n_backends++];
    memset(be, 0, sizeof(*be));
    copy_field(be->name, sizeof(be->name), child->string);
    be->enabled = 1; /* absent options keep the backend on */
    if (get_bool(child, "enabled", &be->enabled, err, errlen, be->name))
      return -1;
    if (get_bool(child, "supports_qos3", &be->supports_qos3, err, errlen,
                 be->name))
      return -1;
    /* "domain" and anything else: ignored on purpose. */
  }
  return 0;
}

static int parse_default_policy(const cJSON *root, mo_policy_config_t *tmp,
                                char *err, size_t errlen) {
  const cJSON *obj = cJSON_GetObjectItemCaseSensitive(root, "default_policy");

  if (!obj)
    return 0;
  if (!cJSON_IsObject(obj))
    return fail(err, errlen, "default_policy: expected an object");
  if (get_count(obj, "size_threshold_bytes", &tmp->size_threshold_bytes, err,
                errlen, "default_policy"))
    return -1;
  if (get_name(obj, "prefer_small", tmp->prefer_small,
               sizeof(tmp->prefer_small), err, errlen, "default_policy"))
    return -1;
  if (get_name(obj, "prefer_large", tmp->prefer_large,
               sizeof(tmp->prefer_large), err, errlen, "default_policy"))
    return -1;
  return 0;
}

static int parse_rules(const cJSON *root, mo_policy_config_t *tmp, char *err,
                       size_t errlen) {
  const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "type_rules");
  const cJSON *child;
  size_t idx = 0;
  char where[32];

  if (!arr)
    return 0;
  if (!cJSON_IsArray(arr))
    return fail(err, errlen, "type_rules: expected an array");
  cJSON_ArrayForEach(child, arr) {
    const cJSON *match, *backend;
    mo_policy_rule_t *rule;

    snprintf(where, sizeof(where), "type_rules[%zu]", idx++);
    if (tmp->n_rules >= MO_POLICY_RULES_MAX)
      return fail(err, errlen,
                  "type_rules: more than %d rules (first dropped one: %s)",
                  MO_POLICY_RULES_MAX, where);
    if (!cJSON_IsObject(child))
      return fail(err, errlen, "%s: expected an object", where);
    match = cJSON_GetObjectItemCaseSensitive(child, "match");
    if (!match || !cJSON_IsObject(match))
      return fail(err, errlen, "%s.match: expected an object", where);
    backend = opt(child, "backend");
    if (!backend || !cJSON_IsString(backend) ||
        !cJSON_GetStringValue(backend) || !cJSON_GetStringValue(backend)[0])
      return fail(err, errlen, "%s.backend: expected a backend name", where);
    if (mo_policy_backend_find(tmp, cJSON_GetStringValue(backend)) < 0)
      /* A typo here never matches at runtime, which looks exactly like
       * random routing; refusing to load is the only safe answer. */
      return fail(err, errlen, "%s.backend: '%s' is not declared in backends",
                  where, cJSON_GetStringValue(backend));

    rule = &tmp->rules[tmp->n_rules++];
    memset(rule, 0, sizeof(*rule));
    rule->area = MO_POLICY_ANY;
    rule->service = MO_POLICY_ANY;
    rule->operation = MO_POLICY_ANY;
    if (get_int(match, "area", &rule->area, err, errlen, where))
      return -1;
    if (get_int(match, "service", &rule->service, err, errlen, where))
      return -1;
    if (get_int(match, "operation", &rule->operation, err, errlen, where))
      return -1;
    copy_field(rule->backend, sizeof(rule->backend),
               cJSON_GetStringValue(backend));
    {
      const cJSON *reason = opt(child, "reason");
      if (cJSON_IsString(reason) && cJSON_GetStringValue(reason))
        /* A note for humans: truncated, not fatal. */
        copy_field(rule->reason, sizeof(rule->reason),
                   cJSON_GetStringValue(reason));
    }
  }
  return 0;
}

static int parse_fallback(const cJSON *root, mo_policy_config_t *tmp,
                          char *err, size_t errlen) {
  const cJSON *obj = cJSON_GetObjectItemCaseSensitive(root, "fallback");
  const cJSON *rate;
  double d;

  if (!obj)
    return 0;
  if (!cJSON_IsObject(obj))
    return fail(err, errlen, "fallback: expected an object");
  if (get_bool(obj, "enabled", &tmp->fallback_enabled, err, errlen, "fallback"))
    return -1;
  rate = opt(obj, "error_rate_threshold");
  if (rate) {
    if (!cJSON_IsNumber(rate))
      return fail(err, errlen, "fallback.error_rate_threshold: expected a number");
    d = cJSON_GetNumberValue(rate);
    if (d < 0.0 || d > 1.0)
      return fail(err, errlen,
                  "fallback.error_rate_threshold: expected a rate in 0..1");
    tmp->error_rate_threshold = d;
  }
  /* "window_sec": the runtime picks the window; recorded but unused. */
  return 0;
}

/* --- public entry points -------------------------------------------------- */

int mo_policy_config_load_json(const char *text, mo_policy_config_t *cfg,
                               char *err, size_t errlen) {
  mo_policy_config_t tmp;
  cJSON *root = NULL;
  int rc = -1;

  if (err && errlen)
    err[0] = '\0';
  if (!cfg)
    return -1;
  mo_policy_config_default(cfg);
  if (!text || !*text)
    return fail(err, errlen, "config: empty");

  root = cJSON_Parse(text);
  if (!root) {
    const char *ep = cJSON_GetErrorPtr();
    return fail(err, errlen, "invalid JSON near byte %ld",
                ep ? (long)(ep - text) : -1L);
  }
  if (!cJSON_IsObject(root)) {
    fail(err, errlen, "config: expected a JSON object");
    goto out;
  }

  mo_policy_config_default(&tmp);
  if (parse_backends(root, &tmp, err, errlen) != 0)
    goto out;
  if (parse_default_policy(root, &tmp, err, errlen) != 0)
    goto out;
  if (parse_rules(root, &tmp, err, errlen) != 0)
    goto out;
  if (parse_fallback(root, &tmp, err, errlen) != 0)
    goto out;

  *cfg = tmp;
  rc = 0;

out:
  cJSON_Delete(root);
  return rc;
}

int mo_policy_config_load_file(const char *path, mo_policy_config_t *cfg,
                               char *err, size_t errlen) {
  FILE *f;
  long size;
  char *buf;
  int rc;

  if (err && errlen)
    err[0] = '\0';
  if (!cfg)
    return -1;
  mo_policy_config_default(cfg);
  if (!path || !*path)
    return fail(err, errlen, "config path: empty");

  f = fopen(path, "rb");
  if (!f)
    return fail(err, errlen, "cannot open '%s'", path);
  if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0) {
    fclose(f);
    return fail(err, errlen, "cannot read '%s'", path);
  }
  if (size > (long)MO_POLICY_FILE_MAX) {
    fclose(f);
    return fail(err, errlen, "'%s' is %ld bytes; not a router config", path,
                size);
  }
  rewind(f);
  buf = (char *)malloc((size_t)size + 1);
  if (!buf) {
    fclose(f);
    return fail(err, errlen, "out of memory reading '%s'", path);
  }
  if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
    free(buf);
    fclose(f);
    return fail(err, errlen, "cannot read '%s'", path);
  }
  buf[size] = '\0';
  fclose(f);

  rc = mo_policy_config_load_json(buf, cfg, err, errlen);
  free(buf);
  return rc;
}
