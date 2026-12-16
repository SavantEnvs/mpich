#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# Known-answer checks: mayhem/bin/kat_mpl (built by build.sh with normal flags against the clean
# libmpl) parses PMI process-mapping strings and business-card argument strings and prints what it
# computed; each line must equal the expected value below.
KAT="$SRC/mayhem/bin/kat_mpl"
passed=0; failed=0
out=$("$KAT" 2>&1) || { echo "kat_mpl exited non-zero"; failed=$((failed+1)); }
while IFS= read -r want; do
  [ -n "$want" ] || continue
  if grep -qxF -- "$want" <<<"$out"; then passed=$((passed+1)); else echo "FAIL: missing line: $want"; failed=$((failed+1)); fi
done <<'EXPECTED'
rankmap (vector,(0,2,2)): 0 0 1 1 -> (vector,(0,2,2))
rankmap (vector,(0,1,3),(1,1,1)): 0 0 0 1 -> (vector,(0,1,3),1)
rankmap (vector,[0,1]x2): 0 1 0 1 -> (vector,[(0,2,1)]x2)
rankmap (vector,0,1,1,0): 0 1 1 0 -> (vector,0,(1,1,2),0)
rankmap garbage: fail
ifname=10.0.0.1
port=1234
missing=0
encoded=bin#01ABFF$
decoded=3:01abff
EXPECTED
echo "$out"

# The collective-selection JSON loader (src/mpi/coll/src/csel_*.c), through MPI_Init of a singleton
# job: upstream's own tuning file must load and the collectives must compute the right values; a
# file with an unnamed subtree must be rejected with the loader's diagnostic.
CSEL="$SRC/mayhem/bin/csel_json_init"
tmp=$(mktemp -d)
got=$(cd "$tmp" && "$CSEL" "$SRC/src/mpi/coll/coll_selection.json" 2>&1)
if [ "$got" = "allreduce=21 bcast=21" ]; then passed=$((passed+1)); else echo "FAIL: csel default: $got"; failed=$((failed+1)); fi
printf '{"x":{}}' > "$tmp/bad.json"
got=$(cd "$tmp" && "$CSEL" "$tmp/bad.json" 2>&1); rc=$?
if [ $rc -ne 0 ] && grep -qF 'expect a "name=" key' <<<"$got"; then passed=$((passed+1)); else echo "FAIL: csel reject (rc=$rc): $got"; failed=$((failed+1)); fi
rm -rf "$tmp"
emit_ctrf "mpich-kat" "$passed" "$failed" 0
