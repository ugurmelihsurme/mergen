# DEPLOY — closed-network / compiler-only scenario

> Parent doc: [PLAN.md](PLAN.md) · Vendor inventory: [VENDOR.md](VENDOR.md) · Status: matures with Phase 3; the skeleton has been valid since Phase 0.

## Build (developer side)
```bash
# Linux — command that works today (the packaging step comes with B-061)
./scripts/build.sh                          # configure + build
cmake --install build --prefix deploy/linux-x64   # populates the deploy tree
```
```bash
# Zip packaging: ⏳ B-061 — scripts/package.sh/ps1 not written yet
# (when this line lands: deploy/<platform> → mo_maldds-<ver>-<platform>.zip)
```
```powershell
# Windows (VS2022 x64 native prompt or pwsh)
.\scripts\build.ps1 -Config Release   # preset: windows-x64 → deploy\windows-x64\
```
Prerequisite: **only a compiler + CMake ≥3.17**. No internet access needed (all dependencies live in `third_party/`, [VENDOR.md](VENDOR.md)).

## Deploy package contents (`deploy/<platform>/`)
```
include/momaldds/   # facade public headers
lib/                # static libs (default) + cmake/moMalDDS/*.cmake (find_package)
bin/                # demo exes; DLL/so files in shared mode
config/             # mo_dds_router.json
models/             # TestArea.xml etc.
THIRD_PARTY_NOTICES.md
README_{WINDOWS,LINUX}.txt
```

## Consumer integration
1. **find_package:** `find_package(moMalDDS REQUIRED PATHS <deploy>/<platform>/lib/cmake)` → `target_link_libraries(app PRIVATE moMalDDS::momaldds)`
2. **Drop-in:** point directly at the include/lib paths.
3. **NiFi:** REST JSON (`POST /v1/messages`, `GET /v1/streams/{topic}/poll`, `GET /v1/stats`) — with the InvokeHTTP/GetHTTP processors (Phase 3).

## Verification (deploy evidence — tied to the backlog)
- [x] **Vendor integrity:** `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) — every file under `third_party/` is in git; an ignore rule cannot silently drop vendor source (two real cases found on 2026-11-22, VENDOR.md rule 8)
- [x] **Fresh-clone build (network on):** `git clone` → `cmake -S . -B bz -DMO_TRANSPORT_ZMQ=ON` + build + ctest **rc=0**; the same for `-DMO_TRANSPORT_DDS_CYCLONE=ON` **rc=0** (including `libddsc.a`), 2026-11-22
- [ ] Clean checkout + network namespace/air-gap simulation → build succeeds (B-062: `unshare -n` and the Windows MinGW smoke remain)
- [ ] Demo from the zip runs + `/v1/stats` returns JSON (B-052/B-061)

## Windows notes
- `maltcp` is off by default; `third_party/compat/` shim for `sys/time.h` etc. (⛔ blocked by B-004: `sudo dnf install mingw64-gcc-c++ mingw64-libstdc++` for the MinGW C++ compiler).
- MinGW cross-compile smoke: `./scripts/check_cross_mingw.sh` (with the Fedora `mingw64-gcc-c++` package) — catches portability regressions without a Windows machine.