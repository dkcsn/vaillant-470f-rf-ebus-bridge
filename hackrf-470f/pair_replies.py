"""Pair passive 470f request/reply envelopes in ESP packet-history JSON or NDJSON."""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path


def packets(path):
    with path.open() as stream:
        first = stream.readline()
        if not first.strip():
            return
        record = json.loads(first)
        if "packets" in record:
            yield from record["packets"]
        else:
            yield record
            yield from (json.loads(line) for line in stream if line.strip())


def exchanges(records, max_ms=200):
    pending = {}
    previous_ms = 0
    for record in records:
        if "event" in record:
            pending.clear()
            continue
        now = record["received_ms"]
        if now < previous_ms:
            pending.clear()
        previous_ms = now
        frame = bytes.fromhex(record["raw_hex"])
        if len(frame) < 10 or frame[0] != 0xb5 or frame[6] != 0xb5 or len(frame) != 10 + frame[9]:
            continue
        source, target, command, group = frame[4], frame[5], frame[7], frame[8]
        data = frame[10:]
        # A reply exchanges both endpoints and preserves the network prefix and command.
        key = (frame[1:4], source, target, command, group)
        reverse = (frame[1:4], target, source, command, group)
        if reverse in pending:
            when, request = pending.pop(reverse)
            if now - when <= max_ms:
                yield source, command, group, request, data, now - when
                continue
        if target in (0x08, 0x15, 0x26) and data and data[0] == group:
            pending[key] = (now, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    with Path(__file__).with_name("f47-register-map.csv").open() as stream:
        models = {(int(r["register"], 16), int(r["offset"], 16)): r["model"]
                  for r in csv.DictReader(stream) if r["source_file"] == "15.f47.tsp"}
    counts = Counter()
    for source, cmd, group, req, data, latency in exchanges(packets(args.capture)):
        name = f"{source:02X} B5{cmd:02X}/{group:02X}"
        if cmd in (9, 0x13) and len(req) >= 3:
            addr = tuple(req[1:3])
            name += f" {addr[0]:02X}/{addr[1]:02X}"
            if source == 0x15:
                name += " " + models.get(addr, "unmapped")
        if source == 0x15 and cmd == 9 and group == 0x0e and not data:
            name += " write with empty acknowledgement"
            if req[1:3] == bytes.fromhex("5a00") and len(req) == 4:
                name += f" (LCD contrast {req[3]})"
        counts[(name, len(data))] += 1
    for (name, length), count in sorted(counts.items()):
        print(f"{name}, {length} reply bytes, {count} matched exchanges")


if __name__ == "__main__":
    main()
