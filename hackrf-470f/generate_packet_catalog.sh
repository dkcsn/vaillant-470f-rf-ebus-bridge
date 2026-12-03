#!/bin/sh
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output_directory=${1:-"$here/analysis"}
task_tmpdir=$(mktemp -d /tmp/vaillant-packet-catalog.XXXXXX)
trap 'rm -rf -- "$task_tmpdir"' EXIT HUP INT TERM

decoder="$task_tmpdir/decode_cc1101"
combined="$task_tmpdir/all-packets.csv"

cc -O3 -Wall -Wextra "$here/decode_cc1101.c" -o "$decoder" -lm
printf '%s\n' 'source,seconds,bitrate,inverted,frame,kind,value,offset_hz' > "$combined"

for capture in "$here"/maalinger/*.cs8; do
  name=${capture##*/}
  "$decoder" "$capture" |
    awk -v source="$name" 'BEGIN { FS=OFS="," } !/^seconds,/ { print source,$0 }' >> "$combined"
done

node "$here/build_packet_catalog.js" "$combined" "$output_directory"
printf 'Generated %s\n' "$output_directory"
