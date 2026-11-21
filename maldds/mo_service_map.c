/*
 * mo_service_map — see include/momaldds/mo_service_map.h
 * MIT — mo_dds_app
 */
#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "momaldds/mo_service_map.h"

const char *mo_uri_path_n(const char *uri, size_t n, size_t *len_out) {
  const char *end = uri + n;
  const char *scheme = NULL;
  const char *p;
  const char *path = uri;
  size_t len;

  if (!uri || !len_out)
    return NULL;

  for (p = uri; p + 2 < end; p++)
    if (p[0] == ':' && p[1] == '/' && p[2] == '/') {
      scheme = p;
      break;
    }
  if (scheme) {
    path = scheme + 3;
    for (p = path; p < end; p++)
      if (*p == '/') {
        path = p + 1;
        break;
      }
    if (p == end)
      path = end; /* authority only: no path part -> empty path, matches nothing */
  }

  len = (size_t)(end - path);
  while (len > 0 && path[len - 1] == '/')
    len--;
  *len_out = len;
  return path;
}

int mo_uri_path_equal(const char *a, size_t alen, const char *b, size_t blen) {
  return alen == blen && alen > 0 && strncmp(a, b, alen) == 0;
}

/* Splits "<uri>=<port>" into its parts. Returns 0 when the line is malformed. */
static int split_entry(const char *entry, const char **uri_out, size_t *uri_len,
                       int *port_out) {
  const char *sep;
  const char *p;
  long port;

  if (!entry)
    return 0;
  sep = strrchr(entry, '=');
  if (!sep || !*++sep)
    return 0;
  for (p = sep; *p; p++)
    if (!isdigit((unsigned char)*p))
      return 0;

  port = strtol(sep, NULL, 10);
  if (port < 1 || port > 65535)
    return 0;

  *uri_out = entry;
  *uri_len = (size_t)(sep - entry - 1);
  *port_out = (int)port;
  return *uri_len > 0; /* "=6700" has no endpoint to match against */
}

int mo_service_map_entry_valid(const char *entry) {
  const char *uri;
  size_t uri_len;
  int port;
  return split_entry(entry, &uri, &uri_len, &port);
}

int mo_service_map_resolve(mo_service_map_t map, const char *uri, int fallback) {
  size_t uri_len;
  const char *uri_path;
  int i;
  int resolved = fallback;

  if (!map || !uri)
    return fallback;
  uri_path = mo_uri_path_n(uri, strlen(uri), &uri_len);

  for (i = 0; map[i]; i++) {
    const char *entry_uri;
    size_t entry_uri_len;
    size_t entry_path_len;
    const char *entry_path;
    int port;

    if (!split_entry(map[i], &entry_uri, &entry_uri_len, &port))
      continue; /* ignore malformed lines; the fallback port still applies */
    entry_path = mo_uri_path_n(entry_uri, entry_uri_len, &entry_path_len);
    if (mo_uri_path_equal(entry_path, entry_path_len, uri_path, uri_len))
      resolved = port; /* last match wins, so an operator can override earlier lines */
  }
  return resolved;
}
