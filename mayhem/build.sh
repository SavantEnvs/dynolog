#!/usr/bin/env bash
#
# mayhem/build.sh — builds dynolog's fuzz harnesses (sanitized, DWARF 3) and its upstream unit tests
# (normal flags). Dependencies (glog, gflags, fmt, nlohmann-json, gtest) come from apt, installed in
# the image; the build needs no network. Only the daemon-side sources the harnesses reach are
# compiled (not the full daemon, which needs hbt/DCGM/prometheus/otel).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
# libFuzzer coverage instrumentation for every sanitized object (the engine itself links separately).
FUZZ_COMPILE_FLAGS="-fsanitize=fuzzer-no-link"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
VERSION="$(tr -d '[:space:]' < version.txt)"
INC=(-I"$SRC" -DDYNOLOG_VERSION="\"$VERSION\"" -std=c++20)
LIBS=(-lglog -lgflags -lfmt -lpthread)
OUT=/mayhem
B="$SRC/build/mayhem"          # build/ is gitignored upstream
mkdir -p "$B/fuzz" "$B/test"

# Daemon sources the harnesses exercise.
LIB_SRCS=(dynolog/src/LibkinetoConfigManager.cpp dynolog/src/LibkinetoJobRegistry.cpp
          dynolog/src/ServiceHandler.cpp dynolog/src/rpc/SimpleJsonServer.cpp
          dynolog/src/tracing/IPCMonitor.cpp)

# 1) Sanitized project objects (DWARF 3).
objs=()
for s in "${LIB_SRCS[@]}"; do
  o="$B/fuzz/$(echo "$s" | tr '/' '_').o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $FUZZ_COMPILE_FLAGS -O1 "${INC[@]}" -c "$s" -o "$o"
  objs+=("$o")
done
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$B/fuzz/lsan_off.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $FUZZ_COMPILE_FLAGS -O1 "${INC[@]}" -c mayhem/dcgm_stub.cc -o "$B/fuzz/dcgm_stub.o"
objs+=("$B/fuzz/dcgm_stub.o")
$CC  $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/fuzz/standalone_main.o"

# 2) Each harness twice: libFuzzer binary + standalone reproducer.
for h in fuzz_rpc fuzz_ipc; do
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $FUZZ_COMPILE_FLAGS -O1 "${INC[@]}" -c "mayhem/$h.cc" -o "$B/fuzz/$h.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$B/fuzz/$h.o" "${objs[@]}" "$B/fuzz/lsan_off.o" \
       "${LIBS[@]}" -o "$OUT/$h"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/fuzz/$h.o" "${objs[@]}" "$B/fuzz/lsan_off.o" \
       "$B/fuzz/standalone_main.o" "${LIBS[@]}" -o "$OUT/$h-standalone"
done

# 3) Upstream unit tests with NORMAL flags, one runner (test.sh only runs it).
TEST_SRCS=(dynolog/tests/LibkinetoConfigManagerTest.cpp dynolog/tests/StringTest.cpp
           dynolog/src/String.cpp dynolog/src/LibkinetoConfigManager.cpp dynolog/src/LibkinetoJobRegistry.cpp)
$CXX -O1 $COVERAGE_FLAGS "${INC[@]}" "${TEST_SRCS[@]}" -lgtest -lgtest_main "${LIBS[@]}" -o "$B/test/dynolog_tests"
