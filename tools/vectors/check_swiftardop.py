"""Decodes every vector in a directory with SwiftARDOP's streaming receiver
(`ardop-b2b stream`) and compares the result with the vector's sidecar.

    python3 -I tools/vectors/check_swiftardop.py tests/vectors/ardop_win [path/to/ardop-b2b]

The default ardop-b2b is the release build in ~/Developer/XCode/SwiftARDOP/
Tools/SwiftARDOPTools (build it there first with `swift build -c release`).
It also re-encodes every data frame with `ardop-b2b encode` and compares
the waveform sample by sample with the vector (ardop-b2b pads 0.5 s of
silence at each end; that is trimmed).

Each vector must decode the way ARDOP_Win decoded it (`expected.decodeOK`):
RS-correctable frames with the exact payload, RS-excess frames as FAILED
with nothing handed on. Exit status 1 if any frame type, outcome, payload or
encoded sample differs.
"""
import json, os, re, struct, subprocess, sys, tempfile
from pathlib import Path


def read_wav(path):
    b = Path(path).read_bytes()
    i = 12
    while i + 8 <= len(b):
        cid, size = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"data":
            n = size // 2
            return list(struct.unpack("<%dh" % n, b[i + 8:i + 8 + 2 * n]))
        i += 8 + size + (size & 1)
    raise ValueError(f"{path}: no data chunk")


def compare_encoding(b2b, meta, wav, tmp):
    """Returns (ok, detail) comparing ardop-b2b's encoding with the vector."""
    out = Path(tmp) / "enc.wav"
    leader_symbols = str(meta.get("leaderMs", 240) // 20)
    r = subprocess.run([b2b, "encode", f"{meta['frameType']:02X}", meta["payloadHex"],
                        f"{meta['sessionIdentifier']:02X}", leader_symbols, str(out)],
                       capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        return False, "encode failed"
    ref, got = read_wav(wav), read_wav(out)
    first_ref = next((i for i, x in enumerate(ref) if x), 0)
    first_got = next((i for i, x in enumerate(got) if x), 0)
    shift = first_got - first_ref
    if shift < 0:
        return False, "starts early"
    aligned, tail = got[shift:shift + len(ref)], got[shift + len(ref):]
    if len(aligned) != len(ref) or any(tail):
        return False, f"length {len(got) - shift} vs {len(ref)}"
    differ = sum(1 for a, b in zip(ref, aligned) if a != b)
    return differ == 0, f"{differ} samples differ"

def main():
    if len(sys.argv) < 2:
        print(__doc__); return 2
    vec_dir = Path(sys.argv[1])
    b2b = sys.argv[2] if len(sys.argv) > 2 else str(Path.home() / "Developer/XCode/SwiftARDOP/Tools/SwiftARDOPTools/.build/release/ardop-b2b")
    failures, rows = 0, []
    tmp = tempfile.mkdtemp()
    for wav in sorted(vec_dir.glob("*.wav")):
        meta = json.loads(wav.with_suffix(".json").read_text())
        out = subprocess.run([b2b, "stream", str(wav)], capture_output=True, text=True, timeout=120).stdout
        types = re.findall(r"^type=0x([0-9A-F]{2})", out, re.M)
        qual = re.findall(r"quality=(\d+)", out)
        payloads = re.findall(r"^DECODED type=0x[0-9A-F]{2} payload=([0-9A-F]*)", out, re.M)
        got_type = int(types[-1], 16) if types else None
        type_ok = got_type == meta["frameType"]
        expect_ok = meta.get("expected", {}).get("decodeOK", True)
        payload_ok = True
        if not expect_ok:
            payload_ok = not payloads and "DECODED" not in out and re.search(r"^FAILED ", out, re.M) is not None
        elif meta.get("payloadHex"):
            payload_ok = meta["payloadHex"] in payloads
        enc = ""
        enc_ok = True
        if meta.get("kind") == "data":
            enc_ok, detail = compare_encoding(b2b, meta, wav, tmp)
            enc = "encode=identical" if enc_ok else f"encode={detail}"
        ok = type_ok and payload_ok and enc_ok and (not expect_ok or "DECODED" in out)
        failures += not ok
        exp_q = meta.get("expected", {}).get("quality")
        if not expect_ok:
            enc = "failed as expected" if ok else "outcome differs"
        rows.append((meta["frameName"], ok, got_type, qual[-1] if qual else "-", exp_q, enc))
    for name, ok, t, q, eq, enc in rows:
        print(f"{'ok  ' if ok else 'FAIL'} {name:22} type={'-' if t is None else f'0x{t:02X}'} swiftQ={q:>3} ardopWinQ={eq} {enc}")
    print(f"{len(rows)} vectors, {failures} failures")
    return 1 if failures else 0

if __name__ == "__main__":
    sys.exit(main())
