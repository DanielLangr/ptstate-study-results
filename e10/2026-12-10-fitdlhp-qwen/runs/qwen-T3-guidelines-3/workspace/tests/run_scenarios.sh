#!/bin/sh
# Runs the per-thread state scenarios of the engine (skill ptstate-tests), the way front ends use it:
# with the engine compiled in (tests/engine_config.hpp) and against the shared library
# (tests/engine_so_config.hpp). One scenario per process; exit status 0 = passed, 77 = skipped.
#
# Build first: make all
set -eu
B=${1:-build}
CXX=${CXX:-g++}
CXXFLAGS="-std=c++20 -O2 -g -Wall -Wextra"
INC="-Iapp -Ithird_party -Isupport -Itests"

"$CXX" $CXXFLAGS $INC -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"engine_config.hpp"' \
    tests/scenarios.cpp -o "$B/scenarios_in" -L"$B" -lxlib_diag -Wl,-rpath,'$ORIGIN'

"$CXX" $CXXFLAGS $INC -pthread -fopenmp -DPTSTATE_TEST_CONFIG='"engine_so_config.hpp"' \
    tests/scenarios.cpp -o "$B/scenarios_so" -L"$B" -lengine -lxlib_diag -Wl,--no-as-needed -Wl,-rpath,'$ORIGIN'

fail=0
for bin in "$B/scenarios_in" "$B/scenarios_so"; do
    echo "== $bin"
    for name in $("$bin" --list); do
        if out=$("$bin" "$name" 2>&1); then
            echo "  $name: ok"
        else
            st=$?
            if [ "$st" -eq 77 ]; then
                echo "  $name: skipped"
            else
                echo "  $name: FAILED (exit $st)"
                printf '%s\n' "$out" | sed 's/^/    /'
                fail=1
            fi
        fi
    done
done
[ "$fail" -eq 0 ] && echo "scenarios: ok"
exit "$fail"
