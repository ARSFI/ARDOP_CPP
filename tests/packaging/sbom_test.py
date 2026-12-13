#!/usr/bin/env python3
"""scripts/packaging/cyclonedx_sbom.py on stand-in package trees.

    sbom_test.py <cyclonedx_sbom.py>

Where cyclonedx-python-lib is installed (CI's GUI jobs), the output is also
checked against the CycloneDX 1.6 schema.
"""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

script = Path(sys.argv[1])
failures = 0


def check(what: str, ok: bool) -> None:
    global failures
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures += 1


def manifest(qt: str = "6.10.2") -> dict:
    return {
        "package": "ardop-cpp-1.0.0-beta.1-Windows-x64",
        "version": "1.0.0-beta.1",
        "revision": "v1.0.0-beta.1",
        "platform": "Windows-x64",
        "protocol": "ARDOP 1",
        "description": "ARDOP_CPP",
        "supplier": "ARSFI",
        "homepage": "https://github.com/ARSFI/ARDOP_CPP",
        "timestamp": "1765195200",
        "qt_version": qt,
        "compiler_version": "19.44.35215.0",
        "upstream": {"version": "1.0.2.9", "commit": "bc11cb3"},
        "sources": [{
            "name": "miniaudio", "version": "0.11.26", "description": "audio", "spdx": "MIT-0",
            "purl": "pkg:github/mackron/miniaudio@0.11.26",
            "url": "https://github.com/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz",
            "sha256": "838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600",
        }, {
            "name": "Ooura FFT", "version": "2001", "description": "fft", "purl": "pkg:generic/ooura/fft4g@2001",
        }],
    }


def run(work: Path, tree: Path, m: dict, out: Path) -> subprocess.CompletedProcess:
    mpath = work / "manifest.json"
    mpath.write_text(json.dumps(m))
    return subprocess.run([sys.executable, str(script), str(mpath), str(tree), str(out)],
                          capture_output=True, text=True)


with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    tree = work / "windows"
    files = {
        "bin/ardop-gui.exe": b"gui",
        "bin/ardop-tnc.exe": b"tnc",
        "bin/Qt6Core.dll": b"core",
        "bin/Qt6Widgets.dll": b"widgets",
        "bin/platforms/qwindows.dll": b"plugin",
        "bin/msvcp140.dll": b"msvcp",
        "bin/vcruntime140_1.dll": b"vcrt",
        "licenses/qt-sbom/qtbase-6.10.2.spdx": b"SPDXVersion: SPDX-2.3",
        "LICENSE.md": b"MIT",
    }
    for rel, data in files.items():
        (tree / rel).parent.mkdir(parents=True, exist_ok=True)
        (tree / rel).write_bytes(data)
    if hasattr(os, "symlink"):
        os.symlink("LICENSE.md", tree / "LICENSE-link.md")
    out = tree / "ardop-cpp.cdx.json"

    r = run(work, tree, manifest(), out)
    check("the Windows tree gives an SBOM", r.returncode == 0 and out.exists())
    bom = json.loads(out.read_text())
    by_type: dict[str, list[dict]] = {}
    for c in bom["components"]:
        by_type.setdefault(c["type"], []).append(c)
    check("  CycloneDX 1.6", bom["bomFormat"] == "CycloneDX" and bom["specVersion"] == "1.6")
    app = bom["metadata"]["component"]
    check("  the application is ardop-cpp 1.0.0-beta.1, MIT",
          (app["name"], app["version"], app["licenses"]) == ("ardop-cpp", "1.0.0-beta.1", [{"license": {"id": "PolyForm-Noncommercial-1.0.0"}}]))
    check("  descended from ARDOP_Win 1.0.2.9 at bc11cb3",
          app["pedigree"]["ancestors"][0]["purl"] == "pkg:github/ARSFI/ARDOP@bc11cb3")
    check("  the time is the manifest's", bom["metadata"]["timestamp"] == "2025-12-08T12:00:00Z")
    names = sorted(c["name"] for c in by_type.get("file", []))
    check("  every file but itself and the symlink, by path",
          names == sorted(files))
    gui = next(c for c in by_type["file"] if c["name"] == "bin/ardop-gui.exe")
    check("  with its SHA-256", gui["hashes"] == [{"alg": "SHA-256", "content": hashlib.sha256(b"gui").hexdigest()}])
    qt = sorted(c["name"] for c in by_type.get("framework", []))
    check("  the Qt modules found: Core and Widgets", qt == ["Qt6Core", "Qt6Widgets"])
    core = next(c for c in by_type["framework"] if c["name"] == "Qt6Core")
    check("  Qt is LGPL-3.0-only at the manifest's version",
          core["version"] == "6.10.2" and core["licenses"] == [{"license": {"id": "LGPL-3.0-only"}}])
    check("  Qt points at its own SBOM in the package",
          {"type": "bom", "url": "licenses/qt-sbom/qtbase-6.10.2.spdx",
           "comment": "Qt's own SBOM (SPDX), in this package"} in core["externalReferences"])
    libs = {c["name"]: c for c in by_type.get("library", [])}
    check("  the MSVC runtime, at the compiler's version",
          libs.get("Microsoft Visual C++ runtime", {}).get("version") == "19.44.35215.0")
    check("  miniaudio, MIT-0, with its source archive's hash",
          libs["miniaudio"]["licenses"] == [{"license": {"id": "MIT-0"}}]
          and libs["miniaudio"]["externalReferences"][0]["hashes"][0]["content"].startswith("838ba55a"))
    check("  a source with no known licence has no licences entry", "licenses" not in libs["Ooura FFT"])
    deps = {d["ref"]: d["dependsOn"] for d in bom["dependencies"]}
    check("  ardop-cpp depends on each library and Qt module",
          sorted(deps[app["bom-ref"]]) == sorted(c["bom-ref"] for t in ("library", "framework") for c in by_type[t]))
    refs = [c["bom-ref"] for c in bom["components"]] + [app["bom-ref"]]
    check("  bom-refs are unique", len(refs) == len(set(refs)))

    first = out.read_text()
    r = run(work, tree, manifest(), out)
    check("the same tree gives the same SBOM", r.returncode == 0 and out.read_text() == first)

    # A headless Linux tree: no Qt, no MSVC runtime.
    linux = work / "linux"
    (linux / "bin").mkdir(parents=True)
    (linux / "bin/ardop-tnc").write_bytes(b"tnc")
    out2 = linux / "share/doc/ardop/ardop-cpp.cdx.json"
    r = run(work, linux, manifest(qt=""), out2)
    bom2 = json.loads(out2.read_text()) if out2.exists() else {"components": []}
    types2 = sorted({c["type"] for c in bom2["components"]})
    check("a headless tree has files and libraries only", r.returncode == 0 and types2 == ["file", "library"])

    # Qt libraries with no Qt version is a build error, not a silent gap.
    mac = work / "mac"
    (mac / "ARDOP TNC.app/Contents/Frameworks/QtGui.framework/Versions/A").mkdir(parents=True)
    (mac / "ARDOP TNC.app/Contents/Frameworks/QtGui.framework/Versions/A/QtGui").write_bytes(b"gui")
    r = run(work, mac, manifest(qt=""), mac / "x.cdx.json")
    check("Qt in the tree without a Qt version fails", r.returncode != 0 and "no Qt version" in r.stderr)
    r = run(work, mac, manifest(), mac / "x.cdx.json")
    mac_qt = [c["name"] for c in json.loads((mac / "x.cdx.json").read_text())["components"] if c["type"] == "framework"]
    check("a macOS framework is found as a Qt module", r.returncode == 0 and mac_qt == ["Qt6Gui"])

    try:
        from cyclonedx.schema import SchemaVersion
        from cyclonedx.validation.json import JsonStrictValidator
    except ImportError:
        print("skip schema check (pip install 'cyclonedx-python-lib[json-validation]')")
    else:
        for name, text in (("Windows", first), ("headless", out2.read_text())):
            error = JsonStrictValidator(SchemaVersion.V1_6).validate_str(text)
            check(f"the {name} SBOM is valid CycloneDX 1.6" + (f": {error}" if error else ""), error is None)

print(f"{failures} failed")
sys.exit(1 if failures else 0)
