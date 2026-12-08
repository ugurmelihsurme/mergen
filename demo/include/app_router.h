/*
 * app_router — the router start/stop choreography shared by the demo binaries
 * (B-042 / REQ-REP-01), the reporting counterpart of app_log.
 *
 * Owns the process router (one mo_router_t per demo process), registers the
 * backend the demo actually created as the single routing slot, and exposes
 * the note_tx / note_rx hooks the ported CNES app files call from their real
 * send/recv sites — the transport itself (vendor mal/malzmq) is not touched,
 * so the notes live exactly where a message is handed to (or taken from) the
 * backend. scripts/check_routing.sh proves this wiring live.
 *
 * MIT — mo_dds_app
 */
#ifndef APP_ROUTER_H_INCLUDED
#define APP_ROUTER_H_INCLUDED

#include "momaldds/mo_router.h" /* mal_message_t, mo_router_t */

struct mo_backend;

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the process router: loads the config (MO_ROUTER_CONFIG env, else the
 * build-time default config/mo_dds_router.json; a missing/unreadable file is
 * a warning — defaults keep the demo running), inits it, registers
 * `backend_name` (the live backend this process created — the name note_tx
 * attributes messages to MUST be this slot name) and installs it as the
 * process singleton. Call once, BEFORE any actor thread is spawned.
 * A second call is ignored; returns 0 always (reporting must never stop the
 * transport — the demo is the product, the router is the witness). */
int mo_app_router_start(const char *backend_name, struct mo_backend *backend);

/* Shut-down phase 1 — call BEFORE the log sinks are flushed (i.e. before
 * mo_app_log_stop): emits the final partial mo.routing.stats window while
 * the sinks can still carry it, then detaches the instance so any note from
 * a not-yet-joined actor thread becomes a harmless no-op. */
void mo_app_router_stop(void);

/* Shut-down phase 2 — call LAST, after every actor thread is joined
 * (mo_app_destroy_actor): releases the router lock. Split from
 * mo_app_router_stop because the uniform exit rule (B-023) keeps actor
 * threads alive across the log-stop window; locking a released mutex is not
 * an option. Safe to call without a preceding stop; idempotent. */
void mo_app_router_shutdown(void);

/* CLOCK_MONOTONIC in microseconds — wrap a send call with two reads and hand
 * the delta to mo_app_router_note_tx as the measured transport latency. */
unsigned long long mo_app_router_now_us(void);

/* Notes one send attempt: attributes it to the registered slot, lets the
 * emit layer run the policy decision, emit mo.routing.decide, count the real
 * tx and tick the stats window. No-op when the router was never started, is
 * already stopped, or the name is unknown. */
void mo_app_router_note_tx(mal_message_t *msg, int send_rc,
                           unsigned long long latency_us);

/* Notes one received message (real rx counter + window tick; no record of
 * its own — decisions belong to sends). Same no-op rules as note_tx. */
void mo_app_router_note_rx(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_ROUTER_H_INCLUDED */