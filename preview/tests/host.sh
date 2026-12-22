#!/bin/sh
set -eu
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
cc -std=c17 -Wall -Wextra -Werror -Iinclude drivers/tablet/tests/decode.c -o "$t/decode"
"$t/decode"
echo 'PASS tablet decoder bounds'
cc -std=c17 -Wall -Wextra -Werror -Iinclude/aprt/drivers drivers/tablet/tests/poll.c -o "$t/poll"
"$t/poll"
echo 'PASS tablet event queue, stale events, overflow and disconnect'
root=$PWD
cd "${APRT_OUT:-../horizon79}"/build
cc -O1 -fshort-wchar -no-pie -fno-builtin -ffunction-sections -fdata-sections -I. -Icompat -I.tls/bearssl-0.6/inc \
  "$root/preview/tests/shell.c" -Wl,--gc-sections -DAPERTUM_SHELL_STRESS \
  -fsanitize=address,undefined -fno-sanitize-recover=all -o "$t/sh"
ASAN_OPTIONS=detect_leaks=0 "$t/sh"
for src in ../usb-test/hid.c ../input-test/test.c; do
 cc -std=c11 -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all "$src" -o "$t/io"
 ASAN_OPTIONS=detect_leaks=0 "$t/io"
done
