#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
flags=(-std=c11 -O1 -g -fno-omit-frame-pointer -ICore -IHID -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
if [[ ${SANITIZE:-1} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all)
fi
for test in Tests/test_*.c; do
    name="build/tests/$(basename "$test" .c)"
    "${CC:-cc}" "${flags[@]}" Core/*.c HID/*.c "$test" -lm -o "$name"
    "$name"
done
