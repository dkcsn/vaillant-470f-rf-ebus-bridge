#!/bin/sh
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
decoder="$here/decode_cc1101"

cc -O3 -Wall -Wextra "$here/decode_cc1101.c" -o "$decoder" -lm

for capture in "$here"/maalinger/*.cs8; do
    printf '# %s\n' "$(basename "$capture")"
    "$decoder" "$capture"
done
