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
    sources=(Core/*.c HID/*.c "$test")
    if [[ "$test" == Tests/test_channel.c ]]; then
        sources+=(-IShared -ITests/Mocks Shared/AQChannel.c)
    fi
    "${CC:-cc}" "${flags[@]}" "${sources[@]}" -lm -o "$name"
    "$name"
done

if [[ $(uname -s) == Darwin ]]; then
    # Exercise real libnotify state and dispatch across process boundaries.
    xcrun --sdk macosx clang -fobjc-arc -fblocks -Wall -Wextra -Werror -O1 \
        -ICore -IShared -IRuntime -framework Foundation Tests/Darwin/LiveChannel.m \
        Runtime/AQPublisher.m Core/AQDisplay.c Shared/AQChannel.c -o build/tests/LiveChannel
    build/tests/LiveChannel
fi
