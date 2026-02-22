#!/bin/sh
# Build a universal (x86_64 + arm64) macOS binary
set -e

CC="${CC:-cc}"
CFLAGS="-std=c89 -Wall -Wextra -pedantic -O2"
OUT="mpath"

${CC} ${CFLAGS} -target x86_64-apple-macos10.12  -o "${OUT}.x86_64" mpath.c
${CC} ${CFLAGS} -target arm64-apple-macos11       -o "${OUT}.arm64"  mpath.c
lipo -create -output "${OUT}" "${OUT}.x86_64" "${OUT}.arm64"
rm "${OUT}.x86_64" "${OUT}.arm64"

lipo -info "${OUT}"
