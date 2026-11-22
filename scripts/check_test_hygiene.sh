#!/usr/bin/env bash
# check_test_hygiene.sh — guard against pointer-comparison assertions.
#
# Why this exists (measured, not theoretical): tests/test_log_fields.cpp used to
# assert  mo_log_severity_name(x) == "DEBUG".  Both sides are `const char *`, so
# that compares ADDRESSES. In a static build the two literals pool to one
# address and every check passed; rebuilding the same tree BUILD_SHARED_LIBS=ON
# put the library's literal in a different object and all six checks failed
# against an implementation that had not changed. A test that passes by accident
# is worse than no test: it hides the bug and then cries wolf.
#
# The rule: never compare a `const char *` returned by our API to a literal with
# == / !=. Wrap it (std::string(...) or strcmp) so the assertion pins CONTENT.
#
# The list of offending functions is not hardcoded: it is read from the public
# headers, so a new `const char *`-returning API is covered the moment it lands.
#
# Usage: check_test_hygiene.sh [repo_root]     Exit: 0 clean, 1 violations.
set -uo pipefail

ROOT="${1:-}"
if [ -z "$ROOT" ]; then
    ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fi
TESTS="$ROOT/tests"
HDRS="$ROOT/include/momaldds $ROOT/maldds"

[ -d "$TESTS" ] || { echo "TEST HYGIENE: SKIP ($TESTS yok)"; exit 0; }

python3 - "$TESTS" $HDRS <<'PY'
import glob, os, re, sys

tests_dir = sys.argv[1]
hdr_dirs = sys.argv[2:]

# 1. every public function whose return type is `const char *`
cstr_funcs = set()
decl = re.compile(r'\bconst\s+char\s*\*\s*([A-Za-z_]\w*)\s*\(')
for d in hdr_dirs:
    for h in glob.glob(os.path.join(d, '*.h')):
        with open(h, encoding='utf-8', errors='replace') as fh:
            txt = fh.read()
        # strip comments so commented-out examples do not create false rules
        txt = re.sub(r'/\*.*?\*/', ' ', txt, flags=re.S)
        txt = re.sub(r'//[^\n]*', ' ', txt)
        cstr_funcs.update(decl.findall(txt))

if not cstr_funcs:
    print("TEST HYGIENE: SKIP (imza kümesinde 'const char *' dönen fonksiyon yok)")
    sys.exit(0)

# 2. flag `<cstr_func>(...) == "..."` unless wrapped in a content comparison
names = '|'.join(sorted(cstr_funcs, key=len, reverse=True))
bad = re.compile(r'\b(' + names + r')\s*\([^()]*\)\s*[!=]=\s*"')
wrapped = re.compile(r'std::string\s*\(|strcmp\s*\(|std::strcmp\s*\(')

violations = []
for src in sorted(glob.glob(os.path.join(tests_dir, '*.cpp'))):
    with open(src, encoding='utf-8', errors='replace') as fh:
        for n, line in enumerate(fh, 1):
            s = line.strip()
            if s.startswith('//') or s.startswith('*') or s.startswith('/*'):
                continue                      # comment line
            if bad.search(line) and not wrapped.search(line):
                violations.append((src, n, line.strip()))

if violations:
    print(f"TEST HYGIENE: KIRMIZI — {len(violations)} pointer-karşılaştırması")
    for src, n, line in violations:
        print(f"  {os.path.relpath(src)}:{n}: {line}")
    print("Düzeltme: std::string(f(x)) == \"...\" veya strcmp(f(x), \"...\") == 0 kullan.")
    print("Gerekçe: const char* == literal ADRES kıyaslar; statik build yanlışlıkla")
    print("geçer, shared build kırılır. İçeriği sabitle.")
    sys.exit(1)

print(f"TEST HYGIENE: OK ({len(cstr_funcs)} const-char* API'ı tarandı, "
      f"{len(glob.glob(os.path.join(tests_dir, '*.cpp')))} test dosyası temiz)")
PY
