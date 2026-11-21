#ifndef __MALZMQ_LIBRARY_H_INCLUDED__
#define __MALZMQ_LIBRARY_H_INCLUDED__

/* Reconstructed CNES *_library.h for the ZMQ transport (B-011, see BACKLOG.md).
 * malzmq uses libmal for message model, libmalbinary for body (de)serialization
 * and ZeroMQ for the transport itself. */
#include "mal.h"
#include "mal_ctx.h"
#include "mal_endpoint.h"
#include "mal_poller.h"
#include "mal_encoder.h"
#include "mal_decoder.h"
#include "malbinary.h"
#include "malbinary_encoder.h"
#include "malbinary_decoder.h"
#include <zmq.h>
#include <czmq.h>

/* CNES transports use `byte` in their wire helpers (was provided by the
 * original *_library.h). */
typedef unsigned char byte;

#endif