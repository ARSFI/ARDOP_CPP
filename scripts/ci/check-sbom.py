#!/usr/bin/env python3
"""Checks a package's CycloneDX SBOM against the files of the package.

    check-sbom.py [--strict] <sbom .cdx.json> <unpacked package folder>

Every file the SBOM lists must be in the folder with the SHA-256 it gives,
and every file in the folder must be listed (the SBOM's own copy inside the
package apart).  With --strict the SBOM must also pass the strict CycloneDX
1.6 schema, which needs cyclonedx-python-lib[json-validation] (CI installs
version 11); without --strict that check is made when the library is there
and reported as skipped when it is not.
"""
import hashlib
import json
import sys
from pathlib import Path


def main() -> int:
    args = sys.argv[1:]
    strict = "--strict" in args
    args = [a for a in args if a != "--strict"]
    if len(args) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    path, root = Path(args[0]), Path(args[1])
    text = path.read_text(encoding="utf-8")
    bom = json.loads(text)

    schema = "schema check skipped (no cyclonedx-python-lib)"
    failed = False
    try:
        from cyclonedx.schema import SchemaVersion
        from cyclonedx.validation.json import JsonStrictValidator
    except ImportError:
        failed = strict
    else:
        error = JsonStrictValidator(SchemaVersion.V1_6).validate_str(text)
        schema = f"INVALID: {error}" if error else "valid CycloneDX 1.6"
        failed = bool(error)

    kinds: dict[str, int] = {}
    for component in bom["components"]:
        kinds[component["type"]] = kinds.get(component["type"], 0) + 1
    files = {c["name"]: c["hashes"][0]["content"] for c in bom["components"] if c["type"] == "file"}
    bad = [
        name
        for name, digest in files.items()
        if not (root / name).is_file() or hashlib.sha256((root / name).read_bytes()).hexdigest() != digest
    ]
    actual = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file() and not p.is_symlink()}
    unlisted = sorted(n for n in actual - set(files) if not n.endswith("ardop-cpp.cdx.json"))
    print(
        f"   {path.name}: {schema}; {kinds}; hashes {len(files) - len(bad)}/{len(files)};"
        f" unlisted {unlisted[:5] or 'none'}; mismatched {bad[:5] or 'none'}"
    )
    return 1 if failed or bad or unlisted else 0


if __name__ == "__main__":
    sys.exit(main())
