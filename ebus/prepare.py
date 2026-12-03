import csv
import json
import re
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
reference = root / "reference"
output = root / "production"
output.mkdir(exist_ok=True)
html = (reference / "iBOM.html").read_text()
pcb = json.JSONDecoder().raw_decode(html.split("var pcbdata = ", 1)[1])[0]
with zipfile.ZipFile(reference / "Gerber_v0.3.zip") as source:
    with zipfile.ZipFile(output / "PCB.zip", "w") as target:
        for name in sorted(source.namelist()):
            if "/" not in name and not name.endswith(".GDL"):
                target.writestr(source.getinfo(name), source.read(name))
outline = pcb["edges"][0]["svgpath"]
points = list(map(float, re.findall(r"[\d.]+", outline)))
left, bottom = min(points[::2]), max(points[1::2])
scale = 0.254
assert abs((max(points[::2]) - left) * scale - 15.2) < 0.01
assert abs((bottom - min(points[1::2])) * scale - 42.7) < 0.01
with (output / "BOM-review.csv").open("w", newline="") as bom, (output / "CPL-review.csv").open("w", newline="") as cpl:
    parts, placements = csv.writer(bom), csv.writer(cpl)
    parts.writerow(["Comment", "Designator", "Footprint", "Quantity"])
    placements.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
    for count, value, footprint, references, extra in pcb["bom"]["both"]:
        parts.writerow([value, ",".join(ref for ref, index in references), footprint, count])
        for ref, index in references:
            device = pcb["footprints"][index]
            assert ref == device["ref"] and device["layer"] == "F"
            horizontal, vertical = device["center"]
            placements.writerow([ref, round(7 + (horizontal-left)*scale, 4), round(50.3 + (bottom-vertical)*scale, 4), "Top", device["bbox"]["angle"]])
