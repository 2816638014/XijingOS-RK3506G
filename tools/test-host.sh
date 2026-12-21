#!/bin/bash
# Native tests only. No ADB, device logs or board SDK required.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
for test in standby charge-source; do
    g++ -std=c++17 -O2 "tools/test-$test.cpp" -o "build/tests/$test"
    "build/tests/$test"
done
gcc -std=gnu11 -O2 tools/test-gauge-read.c -o build/tests/gauge
build/tests/gauge
