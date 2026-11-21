#ifndef __MALACTOR_LIBRARY_H_INCLUDED__
#define __MALACTOR_LIBRARY_H_INCLUDED__

/* Reconstructed CNES *_library.h for the actor helper (B-013).
 * mal_actor wraps a czmq 3.x zactor around a MAL endpoint/poller/router stack. */
#include "mal_library.h"
#include <czmq.h>

/* Opaque actor handle (was provided by the original *_library.h). */
typedef struct _mal_actor_t mal_actor_t;

#endif