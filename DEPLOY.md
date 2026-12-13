# DEPLOY — closed-network / compiler-only scenario

> Parent doc: [PLAN.md](PLAN.md) · Vendor inventory: [VENDOR.md](VENDOR.md) · Status: Phase 3 complete (2026-12-13, B-051/B-052/B-061/B-062/B-063); the skeleton has been valid since Phase 0.

## Build (developer side)
```bash
# Linux — daily build command (configure + build + install into deploy/linux-x64/)
./scripts/build.sh                          # preset: linux-x64
```
```bash
# Linux — one-shot deploy package (B-061): build + install + zip
./scripts/package.sh                        # preset linux-x64 → deploy/mo_maldds-<ver>-linux-x64.zip
./scripts/package.sh linux-x64-cyclone      # any preset from CMakePresets.json
```
```powershell
# Windows (VS2022 x64 native prompt or pwsh)
.\scripts\build.ps1 -Preset windows-x64     # → deploy\windows-x64\
.\scripts\package.ps1                       # + zip: deploy\mo_maldds-<ver>-windows-x64.zip
```
Prerequisite: **only a compiler + CMake ≥3.17**. No internet access needed (all dependencies live in `third_party/`, [VENDOR.md](VENDOR.md)).

## Deploy package contents (`deploy/<platform>/`)
```
include/momaldds/   # facade public headers
lib/                # static libs (default) + cmake/moMalDDS/*.cmake (find_package)
bin/                # mo_rest_server (always) + demo exes (transport presets
                    # only — the plain tree has no transport to run them on);
                    # DLL/so files in shared mode
config/             # mo_dds_router.json
models/             # TestArea.xml etc.
THIRD_PARTY_NOTICES.md
README_{WINDOWS,LINUX}.txt
```
Zip (`scripts/package.sh` / `package.ps1`): `deploy/mo_maldds-<ver>-<platform>.zip` —
the tree above sits at the ZIP ROOT, so `unzip -d <empty-dir>` (Linux) /
`Expand-Archive -DestinationPath <empty-dir>` (Windows) yields it directly, and
`find_package(moMalDDS REQUIRED PATHS <dir>/lib/cmake)` works as documented
below. The version in the zip name is read from the installed
`moMalDDSConfigVersion.cmake` (source of truth: `project(... VERSION ...)`).
THIRD_PARTY_NOTICES.md ships in the package (B-063 ✅); the per-OS READMEs
join automatically when they land — the scripts copy them if present.

## Consumer integration
1. **find_package:** `find_package(moMalDDS REQUIRED PATHS <deploy>/<platform>/lib/cmake)` → `target_link_libraries(app PRIVATE moMalDDS::momaldds)`
2. **Drop-in:** point directly at the include/lib paths.
3. **NiFi:** REST JSON (`POST /v1/messages`, `GET /v1/streams/{topic}/poll`, `GET /v1/stats`) — with the InvokeHTTP/GetHTTP processors (Phase 3).

## Verification (deploy evidence — tied to the backlog)
- [x] **Vendor integrity:** `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) — every file under `third_party/` is in git; an ignore rule cannot silently drop vendor source (two real cases found on 2026-11-22, VENDOR.md rule 8)
- [x] **Fresh-clone build (network on):** `git clone` → `cmake -S . -B bz -DMO_TRANSPORT_ZMQ=ON` + build + ctest **rc=0**; the same for `-DMO_TRANSPORT_DDS_CYCLONE=ON` **rc=0** (including `libddsc.a`), 2026-11-22
- [x] Clean checkout + network namespace/air-gap simulation → build succeeds (B-062 ✅ 2026-12-13: closing run at `3ccfc2d` — fresh clone, everything under `unshare -rn`: plain/zmq/cyclone/fastdds configure+build+ctest 7/7 each **and** the `mingw-cross` Windows leg producing x86-64 COFF objects)
- [x] Demo from the zip runs + `/v1/stats` returns JSON (verified 2026-12-13: `./scripts/package.sh linux-x64-cyclone` → unzip into an empty dir → `bin/mo_rest_server --policy config/mo_dds_router.json` → POST 200, poll returns the message, stats JSON matches the pushed traffic; the 3-process pubsub demo runs from the unzipped `bin/` — publisher tx=3, subscriber rx=3 on cyclone)

## Windows notes
- `maltcp` is off by default; the in-house `third_party/compat/` shim provides `sys/time.h` + `gettimeofday` for MSVC builds (joins the include path for MSVC only; B-004 ✅ 2026-12-13).
- MinGW cross-compile smoke: `./scripts/check_cross_mingw.sh` (with the Fedora `mingw64-gcc-c++` package) — catches portability regressions without a Windows machine.