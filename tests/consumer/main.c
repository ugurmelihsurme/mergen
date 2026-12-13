/*
 * B-061 consumer smoke: prove the INSTALLED facade works, not just exists.
 * Exercises the frozen pure-core contract (mo_maldds.h): defaults init,
 * publish with no local subscriber (documented OK), poll no-op, destroy.
 * Exit 0 = the packaged library links and runs; non-zero = regression.
 */
#include "momaldds/mo_maldds.h"

#include <stdio.h>

int main(void) {
  mo_maldds_t *h = mo_maldds_init(NULL);
  if (h == NULL) {
    puts("consumer FAIL: init(NULL)");
    return 1;
  }
  /* No subscriber on the channel: publish must still succeed (header rule). */
  const uint8_t payload[] = {1, 2, 3, 4};
  mo_maldds_status_t st =
      mo_maldds_publish(h, "chan0", payload, sizeof(payload));
  if (st != MO_MALDDS_OK) {
    puts("consumer FAIL: publish");
    mo_maldds_destroy(h);
    return 2;
  }
  /* Pure core: poll is a documented no-op returning OK. */
  st = mo_maldds_poll(h, 0);
  if (st != MO_MALDDS_OK) {
    puts("consumer FAIL: poll");
    mo_maldds_destroy(h);
    return 3;
  }
  mo_maldds_destroy(h);
  puts("consumer OK");
  return 0;
}