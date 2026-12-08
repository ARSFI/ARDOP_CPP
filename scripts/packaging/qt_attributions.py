#!/usr/bin/env python3
"""Qt's third-party notices for the GUI packages, from Qt's own SBOM.

Usage: qt_attributions.py <out.md> <qt-version> <sbom.spdx>...

Qt (since 6.8) installs an SPDX 2.3 tag-value document per repository
(qtbase-<version>.spdx, ...).  Each third-party component Qt builds into its
libraries and plugins is a package there, named <Target>_Attribution_<id>
(from the component's qt_attribution.json), or Bundled<Library> for the
libraries Qt builds itself (FreeType, HarfBuzz, libpng, PCRE2, zlib, ...).
This writes them out, with their licence, copyright and source, as the
attribution the LGPLv3 checklist in the plan calls for (plan 02, B2).

Components used only by Qt's tests or build tools are left out; anything
else is listed, even if a given package deploys fewer plugins: listing a
component not shipped is harmless, leaving one out is not.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

# Not in what the packages deploy: Qt's test library, its build-time tools
# and the build system's own entries.
_SKIP_PREFIXES = ("Test_", "TestInternalsPrivate_", "Platform_", "Bootstrap_")


def parse_packages(text: str) -> list[dict[str, str]]:
    """The packages of one SPDX tag-value document, as field -> value.

    Multi-line values are wrapped in <text>...</text>.  A repeated field
    keeps its first value.
    """
    packages: list[dict[str, str]] = []
    current: dict[str, str] | None = None
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        i += 1
        m = re.match(r"^([A-Za-z]+):\s?(.*)$", line)
        if not m:
            continue
        key, value = m.group(1), m.group(2)
        if value.startswith("<text>"):
            value = value[len("<text>"):]
            parts = []
            while "</text>" not in value and i < len(lines):
                parts.append(value)
                value = lines[i]
                i += 1
            parts.append(value.split("</text>", 1)[0])
            value = "\n".join(parts).strip()
        if key == "PackageName":
            current = {"PackageName": value}
            packages.append(current)
        elif current is not None and key not in current:
            current[key] = value
    return packages


def is_attribution(name: str) -> bool:
    if name.startswith(_SKIP_PREFIXES):
        return False
    return "_Attribution_" in name or name.startswith("Bundled")


def comment_field(comment: str, field: str) -> str:
    m = re.search(rf"^\s*{re.escape(field)}:\s*(.+)$", comment, re.MULTILINE)
    return m.group(1).strip() if m else ""


def licence_of(pkg: dict[str, str]) -> str:
    for key in ("PackageLicenseConcluded", "PackageLicenseDeclared"):
        value = pkg.get(key, "")
        if value and value != "NOASSERTION":
            return value
    return comment_field(pkg.get("PackageComment", ""), "License") or "NOASSERTION"


def render(qt_version: str, documents: list[tuple[str, list[dict[str, str]]]]) -> str:
    out = [
        "# Qt third-party notices",
        "",
        f"The Qt {qt_version} libraries and plugins in this package contain the",
        "third-party components below, each under its own licence.  This list",
        "is generated from the SBOM (SPDX) documents of the Qt that was",
        "deployed; those documents are in `qt-sbom/` beside this file.  Licences",
        "are SPDX identifiers: their full texts are at",
        "<https://spdx.org/licenses/>, and Qt's own list is at",
        "<https://doc.qt.io/qt-6/licenses-used-in-qt.html>.",
        "",
        "Qt itself is under the LGPLv3 (`LGPL-3.0.txt`); see",
        "THIRD_PARTY_NOTICES.md for how this package meets it.",
        "",
    ]
    for doc_name, packages in documents:
        chosen = sorted(
            (p for p in packages if is_attribution(p["PackageName"])),
            key=lambda p: (comment_field(p.get("PackageComment", ""), "Name") or p["PackageName"]).lower(),
        )
        if not chosen:
            continue
        out += [f"## {doc_name}", ""]
        for p in chosen:
            comment = p.get("PackageComment", "")
            name = comment_field(comment, "Name") or p["PackageName"]
            version = p.get("PackageVersion", "")
            shown = version if version and version.lower() not in ("noassertion", "unknown") else ""
            out.append(f"### {name}{' ' + shown if shown else ''}")
            out.append("")
            out.append(f"- Licence: {licence_of(p)}")
            copyright_text = p.get("PackageCopyrightText", "")
            if copyright_text and copyright_text != "NOASSERTION":
                out.append("- Copyright:")
                out += [f"  {line.strip()}" for line in copyright_text.splitlines() if line.strip()]
            usage = comment_field(comment, "Qt usage")
            if usage:
                out.append(f"- Used by Qt for: {usage}")
            source = p.get("PackageDownloadLocation", "")
            if source and source not in ("NOASSERTION", "NONE"):
                out.append(f"- Source: <{source}>")
            out.append(f"- Qt target: `{p['PackageName']}`")
            out.append("")
    return "\n".join(out)


def main(argv: list[str]) -> int:
    if len(argv) < 4:
        print(__doc__, file=sys.stderr)
        return 2
    out_path, qt_version, inputs = Path(argv[1]), argv[2], [Path(a) for a in argv[3:]]
    documents = []
    count = 0
    for path in sorted(inputs, key=lambda p: p.name):
        packages = parse_packages(path.read_text(encoding="utf-8", errors="replace"))
        doc_name = path.name.removesuffix(".spdx")
        documents.append((doc_name, packages))
        count += sum(1 for p in packages if is_attribution(p["PackageName"]))
    if count == 0:
        print("qt_attributions: no third-party components found in " + ", ".join(map(str, inputs)), file=sys.stderr)
        return 1
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(render(qt_version, documents), encoding="utf-8", newline="\n")
    print(f"qt_attributions: {count} components from {len(inputs)} SBOM document(s) -> {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
