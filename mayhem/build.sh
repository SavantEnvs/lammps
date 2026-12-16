#!/usr/bin/env bash
#
# mayhem/build.sh — build the LAMMPS fuzz harnesses and the functional-test binary.
#
# Uses upstream's own GNU make build in src/ (no external dependencies, MPI replaced by the
# bundled STUBS library) with the MOLECULE package installed (bonded atom styles, molecule
# topology) for the fuzz build; the test build uses upstream CI's wider package set:
#   build-mayhem-test/ -> upstream's CMake build with its normal flags and its GoogleTest/ctest
#                  unit-test suite (unittest/, -D ENABLE_TESTING=on) plus the lmp executable;
#                  mayhem/test.sh runs both. googletest comes from the pinned tarball the Dockerfile
#                  puts under /opt/toolchains/deps, libyaml from the system (libyaml-dev): offline.
#   mayhemfuzz  -> src/liblammps_mayhemfuzz.a (legacy make), compiled with $SANITIZER_FLAGS
#                  $DEBUG_FLAGS and SanCov; every harness links it.
# Object dirs (src/Obj_*), /build*, generated style headers, installed package sources and the
# libraries are all gitignored upstream and are rebuilt here, so the build works from a
# `git clean -ffdX` tree. Re-running is incremental (cmake/make).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC/src"

# 1) Normal-flags CMake build with upstream's unit tests (mayhem/test.sh runs ctest on it).
#    CMake refuses to configure while src/ holds files the make build generated or installed
#    (style headers, package sources), so those are moved aside (mv keeps their mtimes, and
#    Make.sh/Package.sh only rewrite files whose content changed) and put back afterwards.
GTEST_TGZ=/opt/toolchains/deps/googletest-1.18.0/googletest-1.18.0.tar.gz
[ -f "$GTEST_TGZ" ] || { echo "missing $GTEST_TGZ (mayhem/Dockerfile provides it)" >&2; exit 1; }
STASH="$SRC/src/Obj_mayhemstash"
restore_stash() {
  if [ -d "$STASH" ]; then
    find "$STASH" -maxdepth 1 -type f -exec mv -f {} "$SRC/src/" \;
    rmdir "$STASH"
  fi
}
restore_stash
mkdir -p "$STASH"
trap restore_stash EXIT
for f in style_*.h style_*.cpp packages_*.h package_registry.cpp lmpgitversion.h lmpinstalledpkgs.h; do
  if [ -e "$f" ]; then mv "$f" "$STASH/"; fi
done
for f in MOLECULE/*.cpp MOLECULE/*.h; do
  b=$(basename "$f"); if [ -e "$b" ]; then mv "$b" "$STASH/"; fi
done
#    Package selection: upstream CI's cmake/presets/most.cmake (it also sets BUILD_TOOLS, so the
#    binary2txt checks in the dump tests run), minus what would need the network:
#      VORONOI  - always downloads voro++;
#      MACHDYN  - needs Eigen3, which the image lacks, so CMake would download it;
#      USE_SPGLIB=off - tools/phonon (BUILD_TOOLS) otherwise downloads spglib (find-symmetry is
#                 skipped with it). LEPTON (fuzzed lib/lepton) is in most.cmake and stays on.
cmake -S "$SRC/cmake" -B "$SRC/build-mayhem-test" -C "$SRC/cmake/presets/most.cmake" \
  -D PKG_VORONOI=off -D PKG_MACHDYN=off -D USE_SPGLIB=off -D PKG_LEPTON=on -D BUILD_TOOLS=on \
  -D CMAKE_BUILD_TYPE=RelWithDebInfo -D BUILD_MPI=off -D BUILD_OMP=off -D BUILD_SHARED_LIBS=on \
  -D ENABLE_TESTING=on -D DOWNLOAD_POTENTIALS=off -D GTEST_URL="file://$GTEST_TGZ" \
  -D CMAKE_CXX_FLAGS="$COVERAGE_FLAGS" -D CMAKE_C_FLAGS="$COVERAGE_FLAGS"
cmake --build "$SRC/build-mayhem-test" -j"$MAYHEM_JOBS"
restore_stash
trap - EXIT

# MPI stub library (uninstrumented, like upstream's serial build).
make -C STUBS CC="$CXX" CCFLAGS="-O2 -fPIC -I. $DEBUG_FLAGS"

# Packages: MOLECULE (bond/angle/full/molecular atom styles, bond/angle/... styles).
make yes-molecule

mkdir -p MAKE/MINE
cp MAKE/Makefile.serial MAKE/MINE/Makefile.mayhemfuzz

# 2) Sanitized, SanCov-instrumented library for the harnesses.
make -j"$MAYHEM_JOBS" mode=lib mayhemfuzz \
  CC="$CXX" LINK="$CXX" \
  CCFLAGS="-O1 -std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link" \
  LINKFLAGS="-std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link"

# 3) Harnesses: one libFuzzer binary and one run-once -standalone reproducer each.
LIB="$SRC/src/liblammps_mayhemfuzz.a"
STUBS="$SRC/src/STUBS/libmpi_stubs.a"
INC=(-I"$SRC/src" -I"$SRC/src/STUBS" -DLAMMPS_MEMALIGN=64)
OBJ="$SRC/src/Obj_mayhemfuzz/harness"
mkdir -p "$OBJ"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OBJ/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/standalone_main.o"

for h in script eval read_data molecule read_restart read_dump stl_mesh strmatch pair_table; do
  $CXX -O1 -std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link "${INC[@]}" \
    -c "$SRC/mayhem/harnesses/fuzz_$h.cpp" -o "$OBJ/fuzz_$h.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OBJ/fuzz_$h.o" "$OBJ/lsan_off.o" \
    "$LIB" "$STUBS" -ldl -lm -o "$SRC/fuzz_$h"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OBJ/standalone_main.o" "$OBJ/fuzz_$h.o" "$OBJ/lsan_off.o" \
    "$LIB" "$STUBS" -ldl -lm -o "$SRC/fuzz_$h-standalone"
done

# 4) Harnesses outside the library: the standalone tools/ converters, linked in-process with their
#    main() renamed, and lib/lepton (the LEPTON package's expression library, compiled from its
#    sources without the asmjit JIT). Objects go under the gitignored src/Obj_mayhemfuzz/.
CXXF=(-O1 -std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link)
$CXX "${CXXF[@]}" -c "$SRC/mayhem/harnesses/tool_shim.cpp" -o "$OBJ/tool_shim.o"
for t in binary2txt stl_bin2txt; do
  $CXX "${CXXF[@]}" -Dmain=${t}_main -include "$SRC/mayhem/harnesses/tool_shim.h" \
    -c "$SRC/tools/$t.cpp" -o "$OBJ/tool_$t.o"
done
LEP="$OBJ/lepton"
mkdir -p "$LEP"
for f in "$SRC"/lib/lepton/src/*.cpp; do
  $CXX "${CXXF[@]}" -DLEPTON_BUILDING_STATIC_LIBRARY -I"$SRC/lib/lepton/include" \
    -c "$f" -o "$LEP/$(basename "${f%.cpp}").o"
done
$CXX "${CXXF[@]}" -DLEPTON_USE_STATIC_LIBRARIES -I"$SRC/lib/lepton/include" \
  -c "$SRC/mayhem/harnesses/fuzz_lepton.cpp" -o "$OBJ/fuzz_lepton.o"
for h in binary2txt stl_bin2txt lepton; do
  case $h in
    lepton) objs=("$OBJ/fuzz_lepton.o" "$LEP"/*.o) ;;
    *) $CXX "${CXXF[@]}" "${INC[@]}" -c "$SRC/mayhem/harnesses/fuzz_$h.cpp" -o "$OBJ/fuzz_$h.o"
       objs=("$OBJ/fuzz_$h.o" "$OBJ/tool_$h.o" "$OBJ/tool_shim.o") ;;
  esac
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "${objs[@]}" "$OBJ/lsan_off.o" -lm \
    -o "$SRC/fuzz_$h"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OBJ/standalone_main.o" "${objs[@]}" "$OBJ/lsan_off.o" -lm \
    -o "$SRC/fuzz_$h-standalone"
done
