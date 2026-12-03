import csv
import datetime
import signal
import subprocess
import time
from pathlib import Path

path = Path(__file__).parent / time.strftime("470f-%Y%m%d-%H%M%S.csv")
with path.open("x") as output:
    writer = csv.writer(output)
    writer.writerow(["seconds", "local_time", "low_hz", "bin_hz", "peak_dB_by_bin"])
    with subprocess.Popen(["hackrf_sweep", "-f", "866:871", "-w", "25000", "-l", "24", "-g", "24", "-a", "0", "-p", "0"], stdout=subprocess.PIPE, text=True) as radio:
        start = time.monotonic()
        interval = 0
        peaks = []
        try:
            for row in csv.reader(radio.stdout):
                if int(row[2]) != 866000000:
                    continue
                values = list(map(float, row[6:]))
                peaks = [max(a,b) for a,b in zip(peaks, values)] if peaks else values
                elapsed = time.monotonic() - start
                if elapsed >= interval + 0.25:
                    writer.writerow([round(elapsed,3), row[1].strip(), row[2], row[4], *peaks])
                    output.flush()
                    peaks = []
                    interval = elapsed
                if elapsed >= 75:
                    break
        finally:
            radio.send_signal(signal.SIGINT)
            radio.stdout.close()
