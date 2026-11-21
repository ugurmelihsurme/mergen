/*
 * map_args — collects "--map URI=PORT" transport routing options for the demo
 * binaries (B-013/B-014). Shared by mo_pubsub_demo and mo_invoke_demo so the
 * parsing/validation lives in exactly one place; the entries are handed to
 * mo_backend_create_ex() verbatim and resolved by mo_service_map.
 *
 * MIT — mo_dds_app
 */
#ifndef MO_DEMO_MAP_ARGS_H
#define MO_DEMO_MAP_ARGS_H

#include "momaldds/mo_service_map.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MO_MAX_MAP 15

typedef struct {
  const char *entries[MO_MAX_MAP + 1]; /* NULL-terminated vector */
  unsigned count;
} mo_map_args_t;

/* Registers one "URI=PORT" entry (the text after "--map="). Returns 0 on
 * success, -1 when malformed or the table is full. */
int mo_map_args_add(mo_map_args_t *args, const char *arg);

/* NULL-terminated map for mo_backend_create_ex(), or NULL when no --map was
 * given (which leaves the transport's default URI mapping in charge). */
mo_service_map_t mo_map_args_vector(const mo_map_args_t *args);

#ifdef __cplusplus
}
#endif

#endif /* MO_DEMO_MAP_ARGS_H */
