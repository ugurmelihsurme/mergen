/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2016 CNES
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef __PUBSUB_APP_H_INCLUDED__
#define __PUBSUB_APP_H_INCLUDED__

#ifdef __cplusplus
extern "C" {
#endif

#include "pubsub_app_library.h"

/* Prototypes from the app wiring (B-013 restore; the vendored snapshot lost
 * them — see ccsdsmo_malc_plusdds/test/pubsub_app/src/pubsub_app.c). */
int pubsub_app_create_publisher(bool verbose, mal_ctx_t *mal_ctx,
                                mal_uri_t *publisher_uri, mal_uri_t *broker_uri,
                                mal_encoder_t *encoder, mal_decoder_t *decoder);
int pubsub_app_create_subscriber(bool verbose, mal_ctx_t *mal_ctx,
                                 mal_uri_t *subscriber_uri, mal_uri_t *broker_uri,
                                 mal_encoder_t *encoder, mal_decoder_t *decoder);
int pubsub_app_create_broker(bool verbose, mal_ctx_t *mal_ctx,
                             mal_uri_t *consumer_uri, mal_uri_t *provider_uri,
                             mal_uri_t *broker_uri,
                             mal_encoder_t *encoder, mal_decoder_t *decoder);

typedef struct _pubsub_subscriber_t pubsub_subscriber_t;

void pubsub_app_test(bool verbose);

extern mal_actor_t *publisher_actor;
extern mal_actor_t *subscriber_actor;
extern mal_actor_t *broker_actor;

/* Leaves the transport event loop so main() can join/destroy the actors.
 * Defined in mo_pubsub_demo.c: a role that has finished its interaction uses
 * this instead of terminating the actors of the other processes (B-013). */
void pubsub_app_stop_transport(void);

#ifdef __cplusplus
}
#endif

#endif
