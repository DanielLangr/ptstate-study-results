#!/bin/sh
# Runs the per-thread state scenarios (tests/scenarios.cpp) one per process (T2); exit status 0 passes,
# 77 is skipped. Run with more than one OpenMP runtime (T1) when they are available.
set -u
scenarios=$1
failed=0
for name in $($scenarios --list); do
    status=0
    "$scenarios" "$name" || status=$?
    if [ "$status" -eq 77 ]; then
        echo "$name: skipped"
    elif [ "$status" -ne 0 ]; then
        echo "$name: FAILED (exit $status)" >&2
        failed=1
    else
        echo "$name: ok"
    fi
done
exit "$failed"
