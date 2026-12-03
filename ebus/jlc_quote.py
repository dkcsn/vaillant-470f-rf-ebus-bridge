import csv
from pathlib import Path

folder = Path(__file__).resolve().parent / "production"
codes = dict(zip(
    "Q1 R1 R3 R6 R7 R9 R10 R11 R12 VD2 X1 R2 U1 VD1 Y1 C1 C2 TX RX D1 X2".split(),
    "C916383 C4184 C23196 C23146 C25803 C4172 C4190 C25804 C22966 C85404 C505806 C21190 C33068 C2109 C98194 C13967 C14663 C2295 C2292 C190798 C124378".split(),
))
with (folder / "BOM-review.csv").open() as source, (folder / "BOM-JLC.csv").open("w", newline="") as target:
    writer = csv.writer(target)
    writer.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
    for row in csv.DictReader(source):
        ref = row["Designator"]
        value = {"RX":"KT-0805YG", "TX":"KT-0805R", "VD1":"BZT52C24", "X2":"Header male 1x4 2.54mm"}.get(ref, row["Comment"])
        writer.writerow([value.replace("Ω","ohm"), ref, row["Footprint"], codes[ref.split(",")[0]]])
with (folder / "CPL-review.csv").open() as source, (folder / "CPL-JLC.csv").open("w", newline="") as target:
    reader = csv.DictReader(source)
    writer = csv.DictWriter(target, fieldnames=reader.fieldnames)
    writer.writeheader()
    for row in reader:
        if row["Designator"] == "X2":
            row["Mid X"] = round(float(row["Mid X"]) - 1.27, 4)
        writer.writerow(row)
