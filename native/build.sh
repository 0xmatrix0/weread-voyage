#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output="$here/../extensions/weread-voyage/native/weread-host"
mkdir -p "$(dirname "$output")"
compiler=${ZIG:-zig}
"$compiler" cc -target arm-linux-gnueabi.2.9 -mcpu=cortex_a9 -mfloat-abi=softfp \
    -D_FILE_OFFSET_BITS=64 -std=gnu99 -Wall -Wextra -Werror -O2 -fPIE -pie -s -Wl,--dynamic-linker=/lib/ld-linux.so.3 -Wl,-z,lazy \
    -o "$output.tmp" "$here/weread_host.c" "$here/fsr_input.c" "$here/frontlight.c" "$here/frontlight_async.c" "$here/battery.c" -ldl -pthread
chmod 755 "$output.tmp"
mv -f "$output.tmp" "$output"
