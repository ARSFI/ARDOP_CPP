"""Makes the ardop_win_channel vectors: clean ardop_win frames through the
C++ channel simulator (fading, frequency offset, clock error, upstream pink
noise), decoded by ARDOP_Win's own receiver for the expected results.

    python3 -I tools/vectors/make_channel_vectors.py <ardop-channel> <ardopwin-harness.dll> [outdir]

<ardop-channel> is build/<preset>/tools/channel/ardop-channel;
<ardopwin-harness.dll> is the net10.0 build of tools/ardopwin-harness.
The output (default tests/vectors/ardop_win_channel) is deterministic on
one platform; the fading and frequency-shift stages use libm, so another
platform may differ by an LSB here and there (tests allow for that).

Upstream has no fading, offset or clock-error simulation; these stages port
SwiftARDOP's ARDOPChannel (see tools/channel/include/ardop/channel/channel.hpp).
The S:N for faded frames is each frame's noisy-vector "margin" level
(thresholds.json pass level + 6 dB), relative to the unfaded frame.
"""
import json, subprocess, sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VECTORS = ROOT / "tests" / "vectors"

FRAMES = [
    "4FSK.200.50S.E", "4FSK.500.100.E", "4FSK.2000.600.E", "4PSK.200.100.E",
    "4PSK.1000.100.E", "8PSK.500.100.E", "16QAM.2000.100.E", "ConReq500M",
]

# (name, settings); "snr": "margin" means the frame's pass level + 6 dB.
CONDITIONS = [
    ("offset_p50", {"offsetHz": 50}),
    ("offset_m50", {"offsetHz": -50}),
    ("offset_p90", {"offsetHz": 90}),
    ("clock_p100ppm", {"clockPpm": 100}),
    ("clock_m100ppm", {"clockPpm": -100}),
    ("fading_good", {"fading": "good", "snr": "margin"}),
    ("fading_moderate", {"fading": "moderate", "snr": "margin"}),
    ("fading_poor", {"fading": "poor", "snr": "margin"}),
    ("fading_flutter", {"fading": "flutter", "snr": "margin"}),
    ("combined", {"offsetHz": 30, "clockPpm": 50, "fading": "moderate", "snr": "margin"}),
]


def main():
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    channel, harness = sys.argv[1], sys.argv[2]
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else VECTORS / "ardop_win_channel"
    out.mkdir(parents=True, exist_ok=True)
    thresholds = {f["frameName"]: f for f in json.loads((VECTORS / "ardop_win_noisy" / "thresholds.json").read_text())["frames"]}

    jobs = []
    for fi, frame in enumerate(FRAMES):
        clean_base = frame.replace(".", "_")
        clean = json.loads((VECTORS / "ardop_win" / f"{clean_base}.json").read_text())
        for ci, (cname, cond) in enumerate(CONDITIONS):
            settings = {"snDb": 99, "offsetHz": 0, "clockPpm": 0, "fading": None, "seed": 1000 * (fi + 1) + ci + 1}
            settings.update({k: v for k, v in cond.items() if k != "snr"})
            if cond.get("snr") == "margin":
                settings["snDb"] = min(25, thresholds[frame]["passDb"] + 6)
            args = [channel, str(VECTORS / "ardop_win" / f"{clean_base}.wav"), None,
                    "--snr", str(settings["snDb"]), "--offset", repr(settings["offsetHz"]),
                    "--ppm", repr(settings["clockPpm"]), "--seed", str(settings["seed"])]
            if settings["fading"]:
                args += ["--fading", settings["fading"]]
            wav = out / f"{clean_base}_{cname}.wav"
            args[2] = str(wav)
            subprocess.run(args, check=True)
            jobs.append((wav, clean_base, clean, cname, settings))

    lines = subprocess.run(["dotnet", harness, "decode"] + [str(j[0]) for j in jobs],
                           check=True, capture_output=True, text=True).stdout.splitlines()
    decoded = {d["file"]: d for d in map(json.loads, lines)}
    recorded = datetime.now(timezone.utc).strftime("%Y-%m-%d")
    ok_count = 0
    for wav, clean_base, clean, cname, settings in jobs:
        d = decoded[wav.name]
        expected_host = ("464543" + clean["payloadHex"]) if clean["payloadHex"] else None
        accepted = (d["decodeOK"] and d["statusText"] == clean["expected"]["statusText"]
                    and (expected_host is None or expected_host in d["hostData"]))
        ok_count += accepted
        samples = (wav.stat().st_size - 44) // 2
        sidecar = {
            "formatVersion": 1,
            "frameName": clean["frameName"],
            "frameType": clean["frameType"],
            "kind": "channel",
            "cleanVector": f"ardop_win/{clean_base}",
            "sessionIdentifier": clean["sessionIdentifier"],
            "payloadHex": clean["payloadHex"],
            "payloadLength": clean["payloadLength"],
            "encodedHex": clean["encodedHex"],
            "sampleRate": 12000,
            "sampleCount": samples,
            "leaderMs": clean["leaderMs"],
            "channel": {
                "model": "ardop::channel::apply (SwiftARDOP ARDOPChannel port; noise is Channel.vb's, driven by SplitMix64)",
                "condition": cname,
                **settings,
            },
            "parameters": clean["parameters"],
            "source": "tools/channel ardop-channel on the ardop_win vector; expected from ARDOP_Win 1.0.2.9 (unmodified VB sources) via ardopwin-harness decode",
            "upstreamCommit": clean["upstreamCommit"],
            "recorded": recorded,
            "expected": {
                "decodeOK": accepted,
                "frames": d["frames"],
                "statusText": d["statusText"],
                "quality": d["quality"],
                "lastRcvdFrameQuality": d["lastRcvdFrameQuality"],
                "hostData": d["hostData"],
            },
            "notes": "Clean ardop_win frame, digital silence trimmed, then clock error, fading, frequency offset and pink noise (S:N relative to the unfaded frame, 4096 samples of noise first; snDb above 30 means no noise), clamped to +-32700. Decoders should add silence before and after. expected.decodeOK means ARDOP_Win accepted it with the clean frame's status text and, for data frames, the right payload.",
        }
        wav.with_suffix(".json").write_text(json.dumps(sidecar, indent=2) + "\n")
        print(f"{'ok  ' if accepted else 'FAIL'} {wav.stem:40} Q={d['quality']:3} {d['statusText']}")
    print(f"{len(jobs)} channel vectors, {ok_count} decoded by ARDOP_Win")
    return 0


if __name__ == "__main__":
    sys.exit(main())
