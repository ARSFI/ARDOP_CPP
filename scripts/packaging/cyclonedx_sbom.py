#!/usr/bin/env python3
"""A CycloneDX 1.6 SBOM (JSON) for one installed package tree.

    cyclonedx_sbom.py <manifest.json> <install root> <out.cdx.json>

cmake/ArdopSbom.cmake runs it at install time, so the tree is what the
package holds (CPack's staging folder), after the Qt deployment and
stripping.  The manifest is written at configure time and says what the
build knows: the version, the upstream it ports, the pinned third-party
sources and the Qt version.  The tree says what was shipped: every file,
with its SHA-256, and which Qt modules and runtime libraries are in it.

The output is the same for the same tree and manifest (no random serial
number; the time is the manifest's, from SOURCE_DATE_EPOCH or the commit).
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import sys
import uuid
from datetime import datetime, timezone
from pathlib import Path

SPEC = "1.6"
SCHEMA = "http://cyclonedx.org/schema/bom-1.6.schema.json"

# Qt modules by file name: a macOS framework, a Windows DLL, a Linux library.
QT_MODULE = [
    re.compile(r"(?:^|/)Qt(?P<m>[A-Za-z0-9]+)\.framework/"),
    re.compile(r"(?:^|/)Qt6(?P<m>[A-Za-z0-9]+?)d?\.dll$", re.I),
    re.compile(r"(?:^|/)libQt6(?P<m>[A-Za-z0-9]+)\.so(?:\.[0-9.]+)?$"),
]
MSVC_RUNTIME = re.compile(r"(?:^|/)(?:msvcp140|vcruntime140|concrt140)[A-Za-z0-9_]*\.dll$", re.I)


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def shipped_files(root: Path, skip: Path) -> list[tuple[str, Path]]:
    """Regular files under root (symlinks are not followed or listed), by path."""
    out = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames.sort()
        for name in sorted(filenames):
            p = Path(dirpath) / name
            if p.is_symlink() or not p.is_file() or p.resolve() == skip.resolve():
                continue
            out.append((p.relative_to(root).as_posix(), p))
    out.sort(key=lambda item: item[0])
    return out


def licence(spdx: str | None = None, name: str | None = None) -> list[dict]:
    if spdx:
        return [{"license": {"id": spdx}}]
    if name:
        return [{"license": {"name": name}}]
    return []


def build(manifest: dict, root: Path, out: Path) -> dict:
    version = manifest["version"]
    package = manifest["package"]
    files = shipped_files(root, out)
    paths = [rel for rel, _ in files]

    app_ref = f"pkg:github/ARSFI/ARDOP_CPP@{version}"
    upstream = manifest["upstream"]
    app = {
        "type": "application",
        "bom-ref": app_ref,
        "supplier": {"name": manifest["supplier"], "url": [manifest["homepage"]]},
        "name": "ardop-cpp",
        "version": version,
        "description": manifest["description"],
        "licenses": licence("MIT"),
        "copyright": "Copyright 2014-2026 ARSFI and the ARDOP contributors",
        "purl": app_ref,
        "externalReferences": [{"type": "vcs", "url": manifest["homepage"]}],
        "properties": [
            {"name": "ardop:package", "value": package},
            {"name": "ardop:revision", "value": manifest["revision"]},
            {"name": "ardop:protocol", "value": manifest["protocol"]},
        ],
        "pedigree": {
            "ancestors": [{
                "type": "application",
                "bom-ref": f"pkg:github/ARSFI/ARDOP@{upstream['commit']}",
                "name": "ARDOP_Win",
                "version": upstream["version"],
                "licenses": licence("MIT"),
                "purl": f"pkg:github/ARSFI/ARDOP@{upstream['commit']}",
                "description": "The upstream TNC this is a port of (VB.NET); ported, not linked",
            }],
            "notes": "A C++ port of ARDOP_Win; deviations are listed in docs/PORTING.md.",
        },
    }

    components: list[dict] = []
    depends: list[str] = []

    for dep in manifest.get("sources", []):
        c = {
            "type": "library",
            "bom-ref": dep["purl"],
            "name": dep["name"],
            "version": dep["version"],
            "description": dep["description"],
            "licenses": licence(dep.get("spdx"), dep.get("licence")),
            "purl": dep["purl"],
            "scope": "required",
        }
        if dep.get("url"):
            ref = {"type": "distribution", "url": dep["url"]}
            if dep.get("sha256"):
                ref["hashes"] = [{"alg": "SHA-256", "content": dep["sha256"]}]
            c["externalReferences"] = [ref]
        if not c["licenses"]:
            del c["licenses"]
        components.append(c)
        depends.append(c["bom-ref"])

    qt_version = manifest.get("qt_version") or ""
    modules = sorted({m.group("m") for rel in paths for rx in QT_MODULE if (m := rx.search(rel))})
    if modules and not qt_version:
        raise SystemExit("cyclonedx_sbom.py: Qt libraries are in the tree but the manifest has no Qt version")
    qt_sbom = [rel for rel in paths if re.search(r"(?:^|/)qt-sbom/.+\.spdx$", rel)]
    for module in modules:
        ref = f"pkg:generic/qt/Qt6{module}@{qt_version}"
        c = {
            "type": "framework",
            "bom-ref": ref,
            "supplier": {"name": "The Qt Company Ltd.", "url": ["https://www.qt.io"]},
            "group": "Qt",
            "name": f"Qt6{module}",
            "version": qt_version,
            "description": "Qt, linked dynamically and unmodified; replaceable with a compatible build",
            "licenses": licence("LGPL-3.0-only"),
            "purl": ref,
            "scope": "required",
            "externalReferences": [
                {"type": "source-distribution", "url": "https://download.qt.io/official_releases/qt/"},
                {"type": "vcs", "url": "https://code.qt.io/"},
            ] + [{"type": "bom", "url": rel, "comment": "Qt's own SBOM (SPDX), in this package"} for rel in qt_sbom],
        }
        components.append(c)
        depends.append(ref)

    if any(MSVC_RUNTIME.search(rel) for rel in paths):
        ref = f"pkg:generic/microsoft/vc-runtime@{manifest.get('compiler_version', 'unknown')}"
        components.append({
            "type": "library",
            "bom-ref": ref,
            "supplier": {"name": "Microsoft Corporation"},
            "name": "Microsoft Visual C++ runtime",
            "version": manifest.get("compiler_version", "unknown"),
            "description": "The C++ runtime DLLs beside the programs (app-local), from the Visual Studio redistributable",
            "licenses": licence(name="Microsoft Visual Studio redistributable (Distributable Code)"),
            "purl": ref,
            "scope": "required",
        })
        depends.append(ref)

    file_refs = []
    for rel, p in files:
        ref = f"file:{rel}"
        components.append({
            "type": "file",
            "bom-ref": ref,
            "name": rel,
            "hashes": [{"alg": "SHA-256", "content": sha256(p)}],
        })
        file_refs.append(ref)

    when = datetime.fromtimestamp(int(manifest["timestamp"]), tz=timezone.utc)
    serial = uuid.uuid5(uuid.NAMESPACE_URL, f"{manifest['homepage']}/{package}")
    return {
        "bomFormat": "CycloneDX",
        "specVersion": SPEC,
        "$schema": SCHEMA,
        "serialNumber": f"urn:uuid:{serial}",
        "version": 1,
        "metadata": {
            "timestamp": when.strftime("%Y-%m-%dT%H:%M:%SZ"),
            "lifecycles": [{"phase": "build"}],
            "tools": {"components": [{
                "type": "application",
                "name": "cyclonedx_sbom.py",
                "description": "ARDOP_CPP scripts/packaging/cyclonedx_sbom.py",
                "version": version,
            }]},
            "component": app,
            "supplier": {"name": manifest["supplier"], "url": [manifest["homepage"]]},
            "properties": [{"name": "ardop:platform", "value": manifest["platform"]}],
        },
        "components": components,
        "dependencies": [
            {"ref": app_ref, "dependsOn": depends},
            *({"ref": d, "dependsOn": []} for d in depends),
        ],
        # Every file shipped is listed.  What is inside the Qt libraries is in
        # Qt's own SBOM (where the package carries it), not here.
        "compositions": [{"aggregate": "complete", "assemblies": file_refs}],
    }


def main(argv: list[str]) -> int:
    if len(argv) != 4:
        print(__doc__.strip().splitlines()[2].strip(), file=sys.stderr)
        return 2
    manifest = json.loads(Path(argv[1]).read_text(encoding="utf-8"))
    root, out = Path(argv[2]), Path(argv[3])
    if not root.is_dir():
        print(f"cyclonedx_sbom.py: {root} is not a folder", file=sys.stderr)
        return 1
    bom = build(manifest, root, out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(bom, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    kinds = {}
    for c in bom["components"]:
        kinds[c["type"]] = kinds.get(c["type"], 0) + 1
    print(f"cyclonedx_sbom.py: {out.name}: " + ", ".join(f"{n} {k}" for k, n in sorted(kinds.items())))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
