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

# Two parts, counted together in one CTRF report:
#  1) Upstream's own unit-test suite (unittest/: GoogleTest programs, force-style YAML cases and a
#     few executable checks), built by build.sh in build-mayhem-test/ and run with ctest exactly as
#     upstream CI does (`ctest -LE unstable`, .github/workflows/unittest-*.yml). The only exclusion
#     is upstream's own `unstable` label (tests upstream itself marks as flaky across platforms).
#     ctest's JUnit output is mapped per test: a GoogleTest program counts as passed only if it
#     printed "[  PASSED  ] N tests" with N>0 and no "[  FAILED  ]", as skipped if every case it
#     ran was GTEST_SKIP'ed, failed otherwise; a non-GoogleTest check passes only if ctest passed it
#     and it printed output (its PASS_REGULAR_EXPRESSION/WILL_FAIL is applied by ctest).
#  2) Known-answer tests run through the normal-flags LAMMPS executable (build-mayhem-test/lmp).
#     Each case runs a small input script and compares values LAMMPS prints with known results:
#     the melt example's step-0 thermo line (from upstream's own reference log
#     examples/melt/log.8Apr21.melt.g++.1), expression evaluation, the regex behind
#     utils::strmatch() (is_os()), and write/read round trips of data, restart and dump files and
#     a molecule template.
BUILD="$SRC/build-mayhem-test"
LMP="$BUILD/lmp"
if [ ! -x "$LMP" ] || [ ! -f "$BUILD/CTestTestfile.cmake" ]; then
  echo "missing $LMP or the ctest tree in $BUILD — run mayhem/build.sh first" >&2
  emit_ctrf cmake-ctest 0 1; exit 1
fi
WORK=$(mktemp -d "${TMPDIR:-/tmp}/lammps-test.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
passed=0; failed=0; skipped=0

# --- 1) upstream ctest suite ---
JUNIT="$WORK/junit.xml"
( cd "$BUILD" && ctest -j"$MAYHEM_JOBS" -LE unstable --output-on-failure --output-junit "$JUNIT" \
    --test-output-size-passed 4000000 --test-output-size-failed 4000000 ) \
  | grep -E '^ *[0-9]+/[0-9]+ Test|tests passed|tests failed|Failed|\*\*\*' | tail -n 40 || true
if [ -s "$JUNIT" ]; then
  read -r cp cf cs < <(python3 -I - "$JUNIT" <<'PY'
import re, sys
import xml.etree.ElementTree as ET
p = f = s = 0
for tc in ET.parse(sys.argv[1]).getroot().iter("testcase"):
    out = tc.findtext("system-out") or ""
    ok = tc.get("status") == "run"
    if "[==========]" in out:
        m = re.search(r"\[  PASSED  \] (\d+) test", out)
        npass = int(m.group(1)) if m else 0
        if ok and npass > 0 and "[  FAILED  ]" not in out:
            p += 1
        elif ok and npass == 0 and "[  SKIPPED ]" in out and "[  FAILED  ]" not in out:
            s += 1
        else:
            f += 1
            print("FAIL ctest", tc.get("name"), file=sys.stderr)
    elif ok and out.strip():
        p += 1
    else:
        f += 1
        print("FAIL ctest", tc.get("name"), file=sys.stderr)
print(p, f, s)
PY
)
  if [ -z "${cs:-}" ]; then echo "FAIL ctest: could not read $JUNIT"; cp=0; cf=1; cs=0; fi
  echo "ctest: passed=$cp failed=$cf skipped=$cs"
  passed=$((passed+cp)); failed=$((failed+cf)); skipped=$((skipped+cs))
  [ $((cp+cf+cs)) -gt 0 ] || { echo "FAIL ctest: no test cases in $JUNIT"; failed=$((failed+1)); }
else
  echo "FAIL ctest: no JUnit report"; failed=$((failed+1))
fi

# --- 2) known-answer scripts ---
# check <name> <expected line (fixed string)> : runs the script on stdin
check() {
  local name="$1" expect="$2" out
  # runs of spaces are squeezed on both sides, so column widths do not matter
  out=$(cd "$WORK" && "$LMP" -log none -echo none -nocite 2>&1 | tr -s ' ')
  expect=$(tr -s ' ' <<<"$expect")
  if grep -qF -- "$expect" <<<"$out"; then
    echo "PASS $name"; passed=$((passed+1))
  else
    echo "FAIL $name: expected '$expect'"; echo "$out" | tail -5; failed=$((failed+1))
  fi
}

check melt_step0 " 0 3 -6.7733681 0 -2.2744931 -3.7033504" <<EOF
units lj
atom_style atomic
lattice fcc 0.8442
region box block 0 10 0 10 0 10
create_box 1 box
create_atoms 1 box
mass 1 1.0
velocity all create 3.0 87287 loop geom
pair_style lj/cut 2.5
pair_coeff 1 1 1.0 1.0 2.5
neighbor 0.3 bin
neigh_modify every 20 delay 0 check no
fix 1 all nve
thermo 50
run 0
EOF

check natoms "RESULT natoms=4000" <<EOF
units lj
lattice fcc 0.8442
region box block 0 10 0 10 0 10
create_box 1 box
create_atoms 1 box
print "RESULT natoms=\$(count(all))"
EOF

check expressions "RESULT d=14.000 e=   14.0000 f=2.5 s=hello world n=3" <<'EOF'
variable a equal 2.0
variable b string "hello world"
variable d equal v_a*(3+sqrt(16))
variable e format d %10.4f
variable f equal "ramp(0,1)+2.5 - (v_a > 1) + 1"
variable l index x y z
variable n equal 3
print "RESULT d=$(v_d:%.3f) e=${e} f=${f} s=${b} n=${n}"
EOF

check regex_is_os "RESULT os=1 nomatch=0 class=1" <<'EOF'
variable o equal is_os(^Linux)
variable p equal 'is_os(^Windows$)'
variable c equal is_os([A-Z][a-z]+[^0-9])
print "RESULT os=${o} nomatch=${p} class=${c}"
EOF

check data_restart_dump_roundtrip "RESULT data=32/192 restart=32/192 dump=32 xcm=0.7" <<'EOF'
units lj
atom_style full
lattice fcc 0.8442
region box block 0 2 0 2 0 2
create_box 2 box bond/types 1 extra/bond/per/atom 12 extra/special/per/atom 24
create_atoms 1 box
mass * 1.0
pair_style lj/cut 2.5
pair_coeff * * 1.0 1.0 2.5
bond_style harmonic
bond_coeff 1 100.0 0.7
create_bonds many all all 1 0.0 1.2
write_data rt.data
write_restart rt.restart
write_dump all custom rt.dump id type x y z
clear
atom_style full
pair_style lj/cut 2.5
bond_style harmonic
read_data rt.data
variable a1 equal atoms
variable b1 equal bonds
variable da string ${a1}/${b1}
clear
read_restart rt.restart
variable a2 equal atoms
variable b2 equal bonds
variable rs string ${a2}/${b2}
clear
units lj
lattice fcc 0.8442
region box block 0 2 0 2 0 2
create_box 2 box
read_dump rt.dump 0 x y z box yes add yes
mass * 1.0
variable a3 equal atoms
variable xc equal xcm(all,x)/lx*2
print "RESULT data=${da} restart=${rs} dump=${a3} xcm=$(v_xc:%.1f)"
EOF

cp "$SRC/examples/template/h2o.mol" "$WORK/h2o.mol"
check molecule_template "RESULT molatoms=3 bonds=2 angles=1 q=0.0000" <<'EOF'
units real
atom_style full
region box block -5 5 -5 5 -5 5
create_box 2 box bond/types 1 angle/types 1 extra/bond/per/atom 2 extra/angle/per/atom 1 extra/special/per/atom 2
mass * 1.0
molecule water h2o.mol
create_atoms 0 single 0 0 0 mol water 4711 units box
print "RESULT molatoms=$(count(all)) bonds=$(bonds) angles=$(angles) q=$(charge(all):%.4f)"
EOF

emit_ctrf cmake-ctest "$passed" "$failed" "$skipped"
