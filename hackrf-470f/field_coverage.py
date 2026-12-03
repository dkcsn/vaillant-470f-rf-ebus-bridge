"""Audit passive decoder CSVs against the F47 map without exporting device IDs or values."""
import argparse
import csv
import pathlib
from collections import Counter


def audit(paths):
    mentions, values, schedule, weather, commands = (Counter() for _ in range(5))
    frames = 0
    for path in paths:
        with path.open() as stream:
            for row in csv.DictReader(stream):
                frame = bytes.fromhex(row["frame"])
                if not frame or len(frame) != frame[0] + 3:
                    continue
                frames += 1
                if len(frame) < 13:
                    continue
                dst, primary, secondary, selector, count = frame[6:11]
                data = frame[11:-2]
                commands[(dst, primary, secondary)] += 1
                if primary != 0xb5 or len(data) != count or not data or data[0] != selector:
                    continue
                if secondary == 0x15:
                    schedule[dst] += 1
                if secondary == 0x16:
                    weather[(dst, selector)] += 1
                if dst != 0x15 or len(data) < 3:
                    continue
                address = (data[1], data[2])
                if len(data) == 3 and (secondary,selector) in [(9,0x29),(9,0xd),(0x13,4)]:
                    mentions[address] += 1
                if secondary == 9 and selector == 0xe and len(data) > 3:
                    values[address] += 1
    return frames, mentions, values, schedule, weather, commands


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=pathlib.Path, help="directory with decode_cc1101 output (*.csv)")
    args = parser.parse_args()
    paths = sorted(args.directory.glob("*.csv"))
    if not paths:
        parser.error("no capture CSVs found")
    frames, mentions, values, schedules, weather, commands = audit(paths)
    print("# Passive F47 field coverage\n")
    print(f"{frames} decoder frames across {len(paths)} files. F47 register counts below require destination 0x15.")
    print(f"\n{sum(mentions.values())} address-only mentions cover {len(mentions)} distinct addresses. "
          f"{sum(values.values())} value-bearing frames cover {len(values)} distinct addresses. "
          "A value-bearing frame records what was sent. It does not confirm the receiver applied it.")
    print(f"\nB515 schedule frames: {sum(schedules.values())}. B516/02 weather frames to 0x16: {weather[0x16,2]}.")
    print("\n| Register/offset | Model | Address mentions | Frames carrying a value |")
    print("| --- | --- | ---: | ---: |")
    with pathlib.Path(__file__).with_name("f47-register-map.csv").open() as stream:
        models = {(int(r["register"],16),int(r["offset"],16)):r["model"]
                  for r in csv.DictReader(stream) if r["source_file"] == "15.f47.tsp"}
    for addr in sorted(models.keys() | mentions.keys() | values.keys()):
        print(f"| {addr[0]:02X}/{addr[1]:02X} | {models.get(addr,'Unmapped')} | {mentions[addr]} | {values[addr]} |")
    print("\n| Destination | Primary/secondary | Frames |\n| --- | --- | ---: |")
    for (dst,pri,sec),n in sorted(commands.items()):
        print(f"| {dst:02X} | {pri:02X}/{sec:02X} | {n} |")
    print("""
## Reproduce the capture audit

Run from the project root with the archived 2 MS/s IQ captures present. The decoder verifies the RF checksum. Repeated frames count as separate observations.

```sh
capture_csv=$(mktemp -d)
cc -O3 -Wall -Wextra hackrf-470f/decode_cc1101.c -o "$capture_csv/decoder" -lm
for iq in hackrf-470f/maalinger/*.cs8; do
    "$capture_csv/decoder" "$iq" --weak > "$capture_csv/${iq##*/}.csv"
done
python3 hackrf-470f/field_coverage.py "$capture_csv"
```

The earlier packet catalog documents the original decoder pass. This audit uses the weak-signal pass on the same recordings. An empty row means the decoder found no matching frame in this capture set.""")


if __name__ == "__main__":
    main()
