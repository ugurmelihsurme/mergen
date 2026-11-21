/* Test entry point for the MAL Binary / Split-Binary roundtrip suite (B-002).
 * encoding_test1() already returns the pass/fail status; we map it to exit code. */
#include <stdbool.h>
#include <stdio.h>

bool encoding_test1(bool split, bool verbose);

int main(void) {
  bool ok = true;

  printf("[malbinary]      non-split roundtrip: ");
  ok &= encoding_test1(false, false);
  printf("[malsplitbinary] split roundtrip:     ");
  ok &= encoding_test1(true, false);

  printf("ENCODING TEST: %s\n", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}