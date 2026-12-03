"""Compare direct @ext register models in two Vaillant TypeSpec files."""
import argparse
import re
from pathlib import Path


def definitions(path):
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(), flags=re.S)
    enums = dict(re.findall(r"enum\s+(\w+)\s*\{([^}]*)\}", source))
    models = {}
    pattern = r"@ext\((\w+),\s*(\w+)\)\s*model\s+(\w+)\s*(is\s+[^;]+;|\{[^}]*\})"
    for reg, offset, name, definition in re.findall(pattern, source):
        key = (int(reg, 0), int(offset, 0))
        if key in models:
            raise ValueError(f"{path}: duplicate address {key}")
        for enum in re.findall(r"@values\((\w+)\)", definition):
            definition = definition.replace(enum, enums.get(enum, enum))
        models[key] = (name, "".join(definition.split()))
    if len(models) != source.count("@ext("):
        raise ValueError(f"{path}: unsupported declaration; inspect file")
    return models


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path)
    parser.add_argument("second", type=Path)
    args = parser.parse_args()
    a, b = definitions(args.first), definitions(args.second)
    shared = a.keys() & b.keys()
    matches = sum(a[k] == b[k] for k in shared)
    print(f"{len(a)} and {len(b)} addresses; {len(shared)} shared, {matches} matching definitions")
    for reg, offset in sorted(a.keys() | b.keys()):
        x, y = a.get((reg, offset)), b.get((reg, offset))
        status = "match" if x == y else "different" if x and y else "first only" if x else "second only"
        print(f"{reg:02X}/{offset:02X} {status:12} {x[0] if x else '-'} {y[0] if y else '-'}")


if __name__ == "__main__":
    main()
