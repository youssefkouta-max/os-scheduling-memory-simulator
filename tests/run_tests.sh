#!/bin/sh
# Compiles simulator.c and runs every test case in this folder.
# Usage (from the repository root):  sh tests/run_tests.sh
cd "$(dirname "$0")" || exit 1
gcc -Wall -Wextra ../simulator.c -o simulator_test || exit 1
pass=0
fail=0
for d in */; do
    d=${d%/}
    [ -f "$d/expected_log.txt" ] || continue
    ./simulator_test "$d/config.txt" "$d/processes.txt" "$d/actual_log.txt"
    # the simulator always writes LF; git may check expected logs out as CRLF on Windows
    if tr -d '\r' < "$d/expected_log.txt" | cmp -s - "$d/actual_log.txt"; then
        echo "PASS  $d"
        pass=$((pass + 1))
        rm -f "$d/actual_log.txt"
    else
        echo "FAIL  $d   (compare $d/actual_log.txt with $d/expected_log.txt)"
        fail=$((fail + 1))
    fi
done
rm -f simulator_test simulator_test.exe
echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
