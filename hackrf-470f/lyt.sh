#!/bin/sh
set -eu
command -v hackrf_info >/dev/null
hackrf_info
folder=$(mktemp -d "${TMPDIR:-/tmp}/vaillant-470f.XXXXXX")
printf 'Målemappe: %s\n' "$folder"
if ! hackrf_sweep -f 866:871 -w 25000 -l 24 -g 24 -a 0 -p 0 -N 200 -r "$folder/spectrum.csv"; then
    printf 'Frekvenssweep utilgængeligt. Fortsætter med direkte IQ-optagelse.\n'
fi
hackrf_transfer -r "$folder/868500000Hz_8000000sps.cs8" -f 868500000 -s 8000000 -n 40000000 -l 24 -g 24 -a 0 -p 0
