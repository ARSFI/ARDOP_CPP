#!/usr/bin/env python3
"""Pat peer-to-peer over two ARDOP TNCs: Pat A (W1AW) dials Pat B (K1ABC)
through TNC A and TNC B (ardop-tnc and/or ardopcf), and each station
delivers a message to the other in the one B2F session.

  pat_p2p.py --a cpp --b cf --cpp ardop-tnc --cf ardopcf --workdir /tmp/p2p \
             --a-rx ardopA_rx --a-tx ardopA_tx --b-rx ardopB_rx --b-tx ardopB_tx

Device names are each TNC's own: ardop-tnc matches its device list (by the
part in parentheses, ignoring case), ardopcf takes ALSA names.  The ardop-tnc
--*-name options give ardop-tnc's names where they differ from ardopcf's.
Exit status 0 when both messages arrive.
"""
import argparse
import glob
import json
import os
import shutil
import signal
import subprocess
import sys
import time

p = argparse.ArgumentParser()
p.add_argument("--a", choices=["cpp", "cf"], default="cpp")
p.add_argument("--b", choices=["cpp", "cf"], default="cf")
p.add_argument("--cpp", default="ardop-tnc")
p.add_argument("--cf", default="ardopcf")
p.add_argument("--pat", default="pat")
p.add_argument("--cpp-args", default="", help="extra ardop-tnc arguments, e.g. \"--audio-backend alsa\"")
p.add_argument("--workdir", required=True)
p.add_argument("--port", type=int, default=18515, help="TNC A's command port; TNC B's is port + 10")
p.add_argument("--bw", type=int, default=500, help="ARQ bandwidth (MAX)")
for side in ("a", "b"):
    for d in ("rx", "tx"):
        p.add_argument(f"--{side}-{d}", required=True, help=f"TNC {side.upper()} {d} device (ardopcf's name)")
        p.add_argument(f"--{side}-{d}-cpp", help=f"ardop-tnc's name for it, if different")
p.add_argument("--size", type=int, default=2000, help="message body size (bytes)")
p.add_argument("--timeout", type=float, default=600)
args = p.parse_args()
for _opt in ("cpp", "cf", "logdir", "workdir"):  # the TNCs run in their log directories
    _v = getattr(args, _opt, None)
    if _v and (os.sep in _v or _opt.endswith("dir")):
        setattr(args, _opt, os.path.abspath(os.path.expanduser(_v)))

CALL = {"a": "W1AW", "b": "K1ABC"}
GRID = {"a": "FN31pr", "b": "FN42aa"}
shutil.rmtree(args.workdir, ignore_errors=True)
os.makedirs(args.workdir)
procs = []


def tnc(side, kind, port):
    rx, tx = getattr(args, f"{side}_rx"), getattr(args, f"{side}_tx")
    log = os.path.join(args.workdir, f"tnc-{side}-{kind}.log")
    if kind == "cpp":
        rx = getattr(args, f"{side}_rx_cpp") or rx
        tx = getattr(args, f"{side}_tx_cpp") or tx
        cmd = [args.cpp, "--port", str(port), "--capture", rx, "--playback", tx, "--log", log, "--keep-listening"] + args.cpp_args.split()
        proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    else:
        logdir = os.path.join(args.workdir, f"ardopcf-{side}")
        os.makedirs(logdir)
        cmd = [args.cf, str(port), rx, tx, "-m", "-l", logdir, "-G", "0"]
        proc = subprocess.Popen(cmd, stdout=open(log, "w"), stderr=subprocess.STDOUT, cwd=logdir)
    procs.append(proc)
    return proc


def pat_dir(side):
    return os.path.join(args.workdir, f"pat-{side}")


def pat(side, *rest, **kw):
    d = pat_dir(side)
    return [args.pat, "--config", f"{d}/config.json", "--mbox", f"{d}/mbox", "--log", f"{d}/pat.log",
            "--event-log", f"{d}/events.log", "--mycall", CALL[side], *rest]


def configure(side, port):
    d = pat_dir(side)
    os.makedirs(d)
    subprocess.run(pat(side, "mps", "list"), capture_output=True)  # writes the default config
    path = f"{d}/config.json"
    c = json.load(open(path))
    c["mycall"] = CALL[side]
    c["locator"] = GRID[side]
    c["ardop"]["addr"] = f"127.0.0.1:{port}"
    c["ardop"]["arq_bandwidth"] = {"Forced": False, "Max": args.bw}
    c["ardop"]["connect_requests"] = 5
    c["ardop"]["cwid_enabled"] = False
    c["http_addr"] = f"127.0.0.1:{port + 3000}"
    c["version_reporting_disabled"] = True
    json.dump(c, open(path, "w"), indent=2)


def compose(side, to, subject):
    text = f"Interop test from {CALL[side]} to {CALL[to]}. "
    body = (text * (args.size // len(text) + 1))[: args.size]
    r = subprocess.run(pat(side, "compose", "-s", subject, CALL[to]), input=body.encode(), capture_output=True)
    if r.returncode != 0:
        print(r.stdout.decode(), r.stderr.decode())
        raise SystemExit(f"compose on {side} failed")
    return subject


def inbox_subjects(side):
    subjects = []
    for f in glob.glob(f"{pat_dir(side)}/mbox/{CALL[side]}/in/*.b2f"):
        for line in open(f, "rb").read().split(b"\r\n"):
            if line.startswith(b"Subject: "):
                subjects.append(line[9:].decode(errors="replace"))
            if not line:
                break
    return subjects


def stop_all():
    for proc in procs:
        if proc.poll() is None:
            proc.send_signal(signal.SIGINT)
    for proc in procs:
        try:
            proc.wait(5)
        except subprocess.TimeoutExpired:
            proc.kill()


ok = False
try:
    tnc("a", args.a, args.port)
    tnc("b", args.b, args.port + 10)
    configure("a", args.port)
    configure("b", args.port + 10)
    sa = compose("a", "b", f"P2P {args.a}->{args.b} from A")
    sb = compose("b", "a", f"P2P {args.a}->{args.b} from B")
    time.sleep(2)
    # Pat B listens on its TNC; Pat A dials through its own.
    listener = subprocess.Popen(pat("b", "--listen", "ardop", "http"), stdout=open(f"{pat_dir('b')}/stdout.txt", "w"),
                                stderr=subprocess.STDOUT)
    procs.insert(0, listener)
    time.sleep(8)  # the TNCs' codecs start; Pat B initialises its TNC
    t0 = time.time()
    r = subprocess.run(pat("a", "connect", f"ardop:///{CALL['b']}"), capture_output=True, timeout=args.timeout)
    took = time.time() - t0
    open(f"{pat_dir('a')}/connect.txt", "wb").write(r.stdout + r.stderr)
    print((r.stdout + r.stderr).decode(errors="replace")[-3000:])
    time.sleep(3)
    got_b, got_a = inbox_subjects("b"), inbox_subjects("a")
    print(f"pat connect exit {r.returncode} after {took:.1f} s")
    print(f"K1ABC inbox: {got_b}")
    print(f"W1AW inbox: {got_a}")
    ok = r.returncode == 0 and sa in got_b and sb in got_a
finally:
    stop_all()
print("RESULT pat", f"{args.a}->{args.b}", f"{args.bw}MAX", "PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
