/*
 * mo_backend_cyclone — Cyclone DDS backend for the MO transport layer (B-021).
 *
 * Wraps the vendored Cyclone DDS 0.10.5 in the mo_backend_ops vtable, the
 * same way backend_zmq.c wraps CNES malzmq (REQ-DEP-01). Direct pub/sub,
 * no broker: every endpoint owns a DDS topic + reader; a writer toward the
 * destination topic is created lazily on first send. The wire payload is
 * the mo_dds_core v1 envelope inside the generated MoDDS_Payload type.
 *
 * Cyclone 0.10.5 API notes (they differ from newer releases):
 *   - create_* return dds_entity_t (int32_t): >0 (topic: >=0) on success,
 *     a negative dds_return_t error code on failure. "Not created yet" is
 *     tracked with an explicit -1 sentinel, never 0.
 *   - dds_take/dds_read return the NUMBER of samples read (0 = none,
 *     negative = error), not DDS_RETCODE_OK.
 *   - dds_waitset_wait(ws, xs, nxs, timeout) returns triggered entities,
 *     0 on timeout; dds_waitset_detach(ws, entity) takes 2 arguments.
 *   - samples are freed with the generated _free macro (dds_sample_free).
 *   - dds_take with a NULL buffer returns a reader-LOAN (the sample is
 *     cached on the reader): release it with dds_return_loan(), never with
 *     dds_sample_free() — the latter double-frees at reader delete.
 *
 * Domain selection: MO_DDS_DOMAIN env (decimal), else the "port" argument.
 *
 * MIT — mo_dds_app
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dds/dds.h"

#include "mal.h"
#include "mal_ctx.h"
#include "mal_endpoint.h"
#include "mal_message.h"
#include "mal_poller.h"

#include "momaldds/backend_ops.h"
#include "momaldds/mo_dds_core.h"
#include "gen/mo_payload.h"

#define CY_MAX_WRITERS 16
#define CY_MAX_POLLERS 64
#define CY_ENTITY_NONE (-1) /* sentinel: entity not created yet */

struct cy_writer {
  char *topic;
  dds_entity_t topic_ent;
  dds_entity_t writer;
};

typedef struct {
  mo_backend_t *backend;
  mal_ctx_t *mal_ctx;
  dds_entity_t participant;
  dds_qos_t *qos;
  struct cy_writer writers[CY_MAX_WRITERS];
  int n_writers;
} cy_impl_t;

typedef struct {
  char *topic;
  dds_entity_t topic_ent;
  dds_entity_t reader;
  mal_endpoint_t *mal_ep;
} cy_endpoint_t;

typedef struct {
  dds_entity_t waitset;
  cy_endpoint_t *eps[CY_MAX_POLLERS];
  int n_eps;
} cy_poller_t;

/* The mal binding hooks receive the mo_backend_t* we hand to set_binding;
 * the impl (and all DDS state) lives in backend->impl. */
static cy_impl_t *cy_impl_of(void *backend) {
  return (cy_impl_t *) ((mo_backend_t *) backend)->impl;
}

static mal_uri_t *cy_create_uri(void *backend, char *id) {
  (void) backend;
  size_t n = strlen(id) + 8;
  char *uri = (char *) malloc(n);
  if (uri) {
    snprintf(uri, n, "dds://%s", id);
  }
  return (mal_uri_t *) uri;
}

static void *cy_create_endpoint(void *backend, mal_endpoint_t *ep) {
  cy_impl_t *impl = cy_impl_of(backend);
  cy_endpoint_t *epd = (cy_endpoint_t *) calloc(1, sizeof(*epd));
  dds_entity_t ent;
  if (!epd) {
    return NULL;
  }
  epd->topic_ent = epd->reader = CY_ENTITY_NONE;
  epd->topic = mo_dds_topic_from_uri(mal_endpoint_get_uri(ep));
  if (!epd->topic) {
    free(epd);
    return NULL;
  }
  ent = dds_create_topic(impl->participant, &MoDDS_Payload_desc, epd->topic,
                         impl->qos, NULL);
  if (ent < 0) {
    free(epd->topic);
    free(epd);
    return NULL;
  }
  epd->topic_ent = ent;
  ent = dds_create_reader(impl->participant, epd->topic_ent, impl->qos, NULL);
  if (ent < 0) {
    dds_delete(epd->topic_ent);
    epd->topic_ent = CY_ENTITY_NONE;
    free(epd->topic);
    free(epd);
    return NULL;
  }
  epd->reader = ent;
  epd->mal_ep = ep;
  mal_endpoint_set_endpoint_data(ep, epd);
  return epd;
}

static void cy_destroy_endpoint(void *backend, void **endpoint_p) {
  cy_endpoint_t *epd = (cy_endpoint_t *) *endpoint_p;
  (void) backend;
  if (!epd) {
    return;
  }
  /* The reader belongs to this endpoint alone: delete it now (its cached
   * reader-loan is freed exactly once by dds_reader_delete). The topic is
   * NOT deleted here: dds_create_topic is a lookup on name+participant, so
   * it may be the very entity the lazy writer writes to, and deleting it
   * would take the writer down too. The topic + writer are reclaimed when
   * the participant is deleted in cy_bind_destroy. */
  if (epd->reader != CY_ENTITY_NONE) {
    dds_delete(epd->reader);
  }
  epd->reader = CY_ENTITY_NONE;
  epd->topic_ent = CY_ENTITY_NONE;
  free(epd->topic);
  free(epd);
  *endpoint_p = NULL;
}

static void *cy_create_poller(void *backend, mal_poller_t *poller) {
  cy_impl_t *impl = cy_impl_of(backend);
  cy_poller_t *pd = (cy_poller_t *) calloc(1, sizeof(*pd));
  dds_entity_t ws;
  if (!pd) {
    return NULL;
  }
  pd->waitset = CY_ENTITY_NONE;
  ws = dds_create_waitset(impl->participant);
  if (ws < 0) {
    free(pd);
    return NULL;
  }
  pd->waitset = ws;
  mal_poller_set_poller_data(poller, pd);
  return pd;
}

static void cy_destroy_poller(void *backend, void **poller_p) {
  cy_poller_t *pd = (cy_poller_t *) *poller_p;
  (void) backend;
  if (!pd) {
    return;
  }
  if (pd->waitset >= 0) {
    dds_delete(pd->waitset);
  }
  free(pd);
  *poller_p = NULL;
}

static int cy_poller_add_endpoint(void *backend, mal_poller_t *poller,
                                  mal_endpoint_t *ep) {
  cy_poller_t *pd = (cy_poller_t *) mal_poller_get_poller_data(poller);
  cy_endpoint_t *epd = (cy_endpoint_t *) mal_endpoint_get_endpoint_data(ep);
  (void) backend;
  if (!pd || !epd || pd->n_eps >= CY_MAX_POLLERS) {
    return -1;
  }
  if (dds_waitset_attach(pd->waitset, epd->reader, (dds_attach_t) (intptr_t) epd) !=
      DDS_RETCODE_OK) {
    return -1;
  }
  pd->eps[pd->n_eps++] = epd;
  return 0;
}

static int cy_poller_del_endpoint(void *backend, mal_poller_t *poller,
                                  mal_endpoint_t *ep) {
  cy_poller_t *pd = (cy_poller_t *) mal_poller_get_poller_data(poller);
  cy_endpoint_t *epd = (cy_endpoint_t *) mal_endpoint_get_endpoint_data(ep);
  int i;
  (void) backend;
  if (!pd || !epd) {
    return -1;
  }
  dds_waitset_detach(pd->waitset, epd->reader);
  for (i = 0; i < pd->n_eps; i++) {
    if (pd->eps[i] == epd) {
      pd->eps[i] = pd->eps[--pd->n_eps];
      break;
    }
  }
  return 0;
}

static int cy_send_message(void *backend, mal_endpoint_t *ep,
                           mal_message_t *msg) {
  cy_impl_t *impl = cy_impl_of(backend);
  mal_uri_t *uri_to = mal_message_get_uri_to(msg);
  char *topic;
  struct cy_writer *w = NULL;
  char *buf = NULL;
  unsigned int len = 0;
  MoDDS_Payload p;
  int i, rc;
  (void) ep;
  if (!uri_to) {
    return -1;
  }
  topic = mo_dds_topic_from_uri(uri_to);
  if (!topic) {
    return -1;
  }
  for (i = 0; i < impl->n_writers; i++) {
    if (strcmp(impl->writers[i].topic, topic) == 0) {
      w = &impl->writers[i];
      break;
    }
  }
  if (!w && impl->n_writers < CY_MAX_WRITERS) {
    w = &impl->writers[impl->n_writers];
    w->topic = topic;
    w->topic_ent = w->writer = CY_ENTITY_NONE;
    topic = NULL; /* ownership moved into the writer slot */
    w->topic_ent =
        dds_create_topic(impl->participant, &MoDDS_Payload_desc, w->topic,
                         impl->qos, NULL);
    if (w->topic_ent >= 0) {
      w->writer =
          dds_create_writer(impl->participant, w->topic_ent, impl->qos, NULL);
    }
    if (w->writer < 0) {
      if (w->topic_ent >= 0) {
        dds_delete(w->topic_ent);
      }
      free(w->topic);
      w->topic = NULL;
      w->topic_ent = w->writer = CY_ENTITY_NONE;
      return -1;
    }
    impl->n_writers++;
  }
  if (topic) {
    free(topic);
  }
  if (!w || w->writer < 0) {
    return -1;
  }
  rc = mo_dds_payload_encode(msg, &buf, &len);
  if (rc) {
    return rc;
  }
  memset(&p, 0, sizeof(p));
  p.data._length = len;
  p.data._maximum = len;
  p.data._buffer = (uint8_t *) buf;
  p.data._release = false; /* dds_write copies; buf stays ours to free */
  rc = dds_write(w->writer, &p);
  free(buf);
  return rc == DDS_RETCODE_OK ? 0 : -1;
}

static int cy_recv_message(void *backend, mal_endpoint_t *ep,
                           mal_message_t **msg) {
  cy_endpoint_t *epd = (cy_endpoint_t *) mal_endpoint_get_endpoint_data(ep);
  void *raw = NULL;
  MoDDS_Payload *sample = NULL;
  dds_sample_info_t si;
  dds_return_t rc;
  int ret;
  (void) backend;
  if (!epd || !msg) {
    return -1;
  }
  rc = dds_take(epd->reader, &raw, &si, 1, 1);
  if (rc < 1 || !raw) {
    return -1; /* no sample available (or DDS error; rc<0) */
  }
  sample = (MoDDS_Payload *) raw;
  ret = mo_dds_payload_decode((const char *) sample->data._buffer,
                              (unsigned int) sample->data._length, msg);
  /* Cyclone 0.10.5: dds_take with a NULL buffer allocates the sample and
   * caches it on the reader as a reader-loan (rd->m_loan, dds_read.c).
   * It must be released with dds_return_loan(); freeing it with
   * dds_sample_free() leaves rd->m_loan dangling and dds_reader_delete()
   * frees it a second time (observed: free(): invalid pointer while the
   * participant teardown cascades into the reader). The decoded message
   * owns independent copies of body/uris, so returning the loan is safe. */
  dds_return_loan(epd->reader, &raw, 1);
  return ret;
}

static int cy_poller_wait(void *backend, mal_poller_t *poller,
                          mal_endpoint_t **ep, int timeout) {
  cy_poller_t *pd = (cy_poller_t *) mal_poller_get_poller_data(poller);
  dds_attach_t triggered = 0;
  dds_return_t n;
  int i;
  (void) backend;
  if (!pd || !ep) {
    return -1;
  }
  n = dds_waitset_wait(pd->waitset, &triggered, 1,
                       (dds_duration_t) timeout * 1000000LL);
  if (n <= 0) {
    return -1; /* timeout (0) or error (negative) */
  }
  /* The trigger blob is the cy_endpoint_t* attached at add_endpoint time;
   * prefer it, fall back to the first endpoint on mismatch (defensive). */
  for (i = 0; i < pd->n_eps; i++) {
    if ((cy_endpoint_t *) (intptr_t) triggered == pd->eps[i]) {
      *ep = pd->eps[i]->mal_ep;
      return 0;
    }
  }
  if (pd->n_eps > 0) {
    *ep = pd->eps[0]->mal_ep;
    return 0;
  }
  return -1;
}

static int cy_destroy_message(void *backend, mal_message_t *message) {
  (void) backend;
  mal_message_destroy(&message, NULL);
  return 0;
}

/* Binding destroy: mal_ctx_destroy() dispatches here with &ctx->
 * mal_binding_ctx (== our backend). Release the DDS entities only; the
 * impl struct itself is freed by cy_destroy, same ownership split as zmq. */
static int cy_bind_destroy(void **backend_p) {
  mo_backend_t *backend = (mo_backend_t *) *backend_p;
  cy_impl_t *impl = backend ? (cy_impl_t *) backend->impl : NULL;
  if (impl) {
    if (impl->participant > 0) {
      dds_delete(impl->participant);
      impl->participant = CY_ENTITY_NONE;
    }
    if (impl->qos) {
      dds_delete_qos(impl->qos);
      impl->qos = NULL;
    }
  }
  *backend_p = NULL;
  return 0;
}

static int cy_bind_start(void *backend) {
  (void) backend;
  return 0;
}

static int cy_bind_stop(void *backend) {
  (void) backend;
  return 0;
}

/* ---- mo_backend_ops lifecycle ------------------------------------------ */

static int cy_create(mo_backend_t *self, const char *hostname, const char *port,
                     mo_service_map_t service_map) {
  cy_impl_t *impl;
  const char *dom = getenv("MO_DDS_DOMAIN");
  long domain = dom ? strtol(dom, NULL, 10) : (port ? strtol(port, NULL, 10) : 0);
  dds_entity_t participant;
  (void) hostname;
  (void) service_map;
  impl = (cy_impl_t *) calloc(1, sizeof(*impl));
  if (!impl) {
    return -1;
  }
  impl->backend = self;
  impl->participant = CY_ENTITY_NONE;
  impl->mal_ctx = mal_ctx_new();
  if (!impl->mal_ctx) {
    goto fail;
  }
  participant = dds_create_participant((dds_domainid_t) domain, NULL, NULL);
  if (participant <= 0) {
    goto fail;
  }
  impl->participant = participant;
  impl->qos = dds_create_qos();
  if (!impl->qos) {
    goto fail;
  }
  /* B-023: reliable + transient-local + keep-all. The CNES demo apps write
   * their first message from initialize(), which can run before DDS discovery
   * has matched the peer's reader; under the default best-effort/volatile QoS
   * such a sample is silently dropped and the scenario stalls at the first
   * hop. With these policies the writer retains samples until a matched
   * reader acknowledges them, so delivery does not depend on discovery
   * timing. KEEP_ALL is unbounded — fine at demo scale; revisit with a depth
   * limit if production throughput ever needs it. */
  dds_qset_reliability(impl->qos, DDS_RELIABILITY_RELIABLE, DDS_INFINITY);
  dds_qset_durability(impl->qos, DDS_DURABILITY_TRANSIENT_LOCAL);
  dds_qset_history(impl->qos, DDS_HISTORY_KEEP_ALL, 1);
  mal_ctx_set_binding(impl->mal_ctx, self, cy_create_uri,
                      cy_create_endpoint, cy_destroy_endpoint,
                      cy_create_poller, cy_destroy_poller,
                      cy_poller_add_endpoint, cy_poller_del_endpoint,
                      cy_send_message, cy_recv_message, cy_poller_wait,
                      cy_destroy_message, cy_bind_start, cy_bind_stop,
                      cy_bind_destroy);
  self->impl = impl;
  return 0;
fail:
  /* Ownership (same rule as backend_zmq.c): once the binding is installed,
   * mal_ctx_destroy() dispatches cy_bind_destroy, which releases the
   * participant + qos — do not release them again here. Before the binding
   * exists, release the pieces directly and skip mal_ctx_destroy (it would
   * dispatch through a NULL binding hook). */
  if (impl->mal_ctx && mal_ctx_get_binding(impl->mal_ctx)) {
    mal_ctx_destroy(&impl->mal_ctx);
    impl->mal_ctx = NULL;
  } else {
    if (impl->participant > 0) {
      dds_delete(impl->participant);
      impl->participant = CY_ENTITY_NONE;
    }
    if (impl->qos) {
      dds_delete_qos(impl->qos);
      impl->qos = NULL;
    }
    if (impl->mal_ctx) {
      /* No binding installed: mal_ctx_destroy() would dispatch through a
       * NULL hook (see backend_zmq.c), so release the struct directly. */
      free(impl->mal_ctx);
      impl->mal_ctx = NULL;
    }
  }
  free(impl);
  self->impl = NULL;
  return -1;
}

static int cy_start(mo_backend_t *self) {
  (void) self;
  return 0;
}

static int cy_stop(mo_backend_t *self) {
  (void) self;
  return 0;
}

static void cy_destroy(mo_backend_t *self) {
  cy_impl_t *impl = (cy_impl_t *) self->impl;
  int i;
  if (!impl) {
    return;
  }
  /* mal_ctx_destroy() dispatches the binding destroy (cy_bind_destroy),
   * which releases the DDS participant + QoS; the impl owns the rest. */
  if (impl->mal_ctx) {
    mal_ctx_destroy(&impl->mal_ctx);
    impl->mal_ctx = NULL;
  }
  for (i = 0; i < impl->n_writers; i++) {
    free(impl->writers[i].topic);
  }
  free(impl);
  self->impl = NULL;
}

static mal_ctx_t *cy_mal_ctx(mo_backend_t *self) {
  cy_impl_t *impl = (cy_impl_t *) self->impl;
  return impl ? impl->mal_ctx : NULL;
}

const mo_backend_ops_t mo_backend_cyclone_ops = {
    "cyclone", cy_create, cy_start, cy_stop, cy_destroy, cy_mal_ctx, NULL};