/*
 * invoke_app demo wiring header (B-014; mirrors pubsub_app.h).
 * MIT — mo_dds_app
 */
#ifndef __INVOKE_APP_H_INCLUDED__
#define __INVOKE_APP_H_INCLUDED__

#ifdef __cplusplus
extern "C" {
#endif

#include "invoke_app_library.h"

/* Defined in mo_invoke_demo.c (app wiring, ported from CNES invoke_app.c). */
int invoke_app_create_provider(bool verbose, mal_ctx_t *mal_ctx,
                               mal_uri_t *provider_uri,
                               mal_encoder_t *encoder, mal_decoder_t *decoder);
int invoke_app_create_consumer(bool verbose, mal_ctx_t *mal_ctx,
                               mal_uri_t *provider_uri,
                               mal_encoder_t *encoder, mal_decoder_t *decoder);

extern mal_actor_t *provider_actor;
extern mal_actor_t *consumer_actor;

/* Leaves the transport event loop so main() can join/destroy the actors.
 * Defined in mo_invoke_demo.c; lets an interaction handler end the process
 * once it has produced its result (split-process demo, B-014). */
void invoke_app_stop_transport(void);

#ifdef __cplusplus
}
#endif

#endif