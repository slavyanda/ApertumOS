#!/bin/sh
# Build the host harnesses after "python3 build.py --setup".
set -eu
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -fno-builtin -Icompat test_bsd.c -o "$out/bsd"
"$out/bsd"
echo "PASS BSD compatibility functions"
build_shell() {
    cc -O1 -fno-builtin -ffunction-sections -fdata-sections -Icompat -I.tls/bearssl-0.6/inc \
        test_unix_host.c -Wl,--gc-sections "$@" -o "$out/shell"
}
build_shell
"$out/shell"
build_shell -no-pie -DAPERTUM_SHELL_STRESS -fsanitize=address,undefined -fno-sanitize-recover=all
ASAN_OPTIONS=detect_leaks=0 "$out/shell"
echo "PASS ASan/UBSan, 200000 parser cases including 5000 dispatches"
