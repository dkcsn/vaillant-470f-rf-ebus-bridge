"""List semantic model names shared by two Vaillant TypeSpec profiles.

Unlike compare_registers.py, this deliberately does not compare @ext values.
Different controller families can use the same extension number below different
@base message families, so an extension alone is not an on-air address.
"""

import argparse
import re
from pathlib import Path


def models(path: Path) -> set[str]:
    source = path.read_text(encoding="utf-8")
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
    return set(re.findall(r"^\s*model\s+([A-Za-z_][A-Za-z0-9_]*)\b", source, re.M))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path)
    parser.add_argument("second", type=Path)
    args = parser.parse_args()
    first, second = models(args.first), models(args.second)
    common = sorted(first & second)
    print(f"{len(first)} and {len(second)} model names; {len(common)} shared")
    print("\n".join(common))


if __name__ == "__main__":
    main()
