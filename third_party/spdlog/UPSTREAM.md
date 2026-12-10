# spdlog (vendored)

- Origin: https://github.com/gabime/spdlog
- Tag: `v1.14.1` · License: **MIT** (`LICENSE`)
- Archive: `https://github.com/gabime/spdlog/archive/refs/tags/v1.14.1.tar.gz`
  - sha256: `1586508029a7d0670dfcb2d97575dcdc242d3868a259742b69f100801ab4e16b`
- Part taken: **only `include/spdlog/`** (header-only usage). The source tree/tests/examples
  were not taken — no source code enters the deploy package.
- Patches: **none.**
- Why spdlog: header-only (no separate CMake target needed for the air-gap build),
  C++11 is enough, cross-platform (MSVC/MinGW/GCC), ready-made sinks:
  `rotating_file_sink` (JSONL file → Filebeat/Fluent Bit/Vector), `udp_sink_st`
  (RFC 5426 syslog), `tcp_sink_st` (RFC 6587 framed syslog → Splunk/QRadar/ELK),
  `stdout_sink`. The schema/field statement is ours: `maldds/mo_log_fields.c`
  (RFC 5424 header + JSON escaping + severity mapping; unit-tested),
  spdlog is only the leveling/formatting/transport layer.
- Build note: `SPDLOG_HEADER_ONLY` is defined; no extra `libspdlog` is compiled.
  On Windows the winsock shim ships inside spdlog (`-lws2_32` is required).
- No leak into the published interface: used only inside `maldds/`; the public header
  `include/momaldds/mo_log.h` is pure C.