/*
 * third_party/compat/sys/time.h — in-house MSVC shim (B-004 / REQ-PORT-01).
 *
 * MSVC ships neither <sys/time.h> nor gettimeofday(); the CNES core chain
 * needs both (malutil/src/clog.c prints a timestamp in every log header).
 * The root CMakeLists adds this directory to the include path for MSVC
 * builds ONLY — MinGW-w64 and Linux have the native header and never see
 * this file.
 *
 * gettimeofday() is implemented over GetSystemTimeAsFileTime(): 100 ns
 * ticks since 1601-01-01 00:00:00 UTC, converted to the UNIX epoch. The
 * resolution is the system clock update interval (~ms); clog() needs
 * second precision. The timezone argument is not supported (always UTC),
 * matching the single call site's gettimeofday(&tv, NULL).
 *
 * In-house code, MIT — THIRD_PARTY_NOTICES.md carries the component row.
 */
#ifndef MO_COMPAT_SYS_TIME_H_INCLUDED
#define MO_COMPAT_SYS_TIME_H_INCLUDED

#if !defined(_WIN32)
#error "third_party/compat/sys/time.h is the MSVC/Windows shim — it must never shadow the native header on POSIX"
#endif

#include <time.h>     /* time_t */
#include <windows.h>  /* GetSystemTimeAsFileTime */

/* 100 ns ticks between 1601-01-01 and the UNIX epoch (1970-01-01):
 * 134774 days * 86400 s * 10^7. Verified against the calendar. */
#define MO_COMPAT_FILETIME_EPOCH_OFFSET 116444736000000000ULL

struct timeval {
  long tv_sec;  /* seconds since the UNIX epoch */
  long tv_usec; /* remainder, microseconds */
};

static inline int gettimeofday(struct timeval *tv, void *tz) {
  FILETIME ft;
  ULARGE_INTEGER ticks;

  (void)tz; /* timezone: unsupported, always UTC (see header note) */
  GetSystemTimeAsFileTime(&ft);
  ticks.LowPart = ft.dwLowDateTime;
  ticks.HighPart = ft.dwHighDateTime;
  if (ticks.QuadPart < MO_COMPAT_FILETIME_EPOCH_OFFSET)
    return -1; /* system clock before 1970: refuse to fabricate a negative time */
  ticks.QuadPart -= MO_COMPAT_FILETIME_EPOCH_OFFSET;
  tv->tv_sec = (long)(ticks.QuadPart / 10000000ULL);
  tv->tv_usec = (long)((ticks.QuadPart % 10000000ULL) / 10ULL);
  return 0;
}

#endif /* MO_COMPAT_SYS_TIME_H_INCLUDED */
