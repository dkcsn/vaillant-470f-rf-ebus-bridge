"""Record ESP packet history locally for a bounded passive RF capture."""
import argparse
import json
import os
import time
import urllib.request
from pathlib import Path


def fetch(host, endpoint):
    with urllib.request.urlopen(f"http://{host}/{endpoint}", timeout=5) as response:
        return json.load(response)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host")
    parser.add_argument("output", type=Path)
    parser.add_argument("--seconds", type=int, default=300)
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error("--seconds must be positive")
    end = time.monotonic() + args.seconds
    seq = uptime = None
    descriptor = os.open(args.output, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(descriptor, "w", buffering=1) as stream:
        def append(record):
            stream.write(json.dumps({**record, "observed_unix_s": time.time()}) + "\n")

        while time.monotonic() < end:
            try:
                status = fetch(args.host, "diagnostics.json")
                snapshot = fetch(args.host, "api/v1/rf-packets")
            except (OSError, ValueError) as err:
                append({"event": "poll_error", "error": str(err)})
            else:
                total = snapshot["total"]
                frames = snapshot["packets"]
                if seq is None or total < seq or status["uptime_ms"] < uptime:
                    append({"event": "capture_start" if seq is None else "restart",
                            "version": snapshot["firmware_version"]})
                    seq = total - len(frames)
                gap = total - len(frames) - seq
                if gap > 0:
                    append({"event": "history_gap", "missed": gap})
                for number, frame in enumerate(frames, total - len(frames) + 1):
                    if number > seq:
                        append({**frame, "sequence": number})
                seq, uptime = total, status["uptime_ms"]
            time.sleep(min(2, max(0, end - time.monotonic())))


if __name__ == "__main__":
    main()
