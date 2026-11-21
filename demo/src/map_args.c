/*
 * map_args — see include/map_args.h
 * MIT — mo_dds_app
 */
#include <stddef.h>

#include "map_args.h"

int mo_map_args_add(mo_map_args_t *args, const char *arg) {
  if (!args || !arg || args->count >= MO_MAX_MAP)
    return -1;
  if (!mo_service_map_entry_valid(arg))
    return -1;
  args->entries[args->count++] = arg; /* argv storage outlives main() */
  args->entries[args->count] = NULL;
  return 0;
}

mo_service_map_t mo_map_args_vector(const mo_map_args_t *args) {
  if (!args || args->count == 0)
    return NULL;
  return args->entries;
}
