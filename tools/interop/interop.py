#!/usr/bin/env python3
"""Interop runs: two ARDOP TNCs (ardop-tnc and/or ardopcf) on one loopback
sound device (BlackHole on macOS, an ALSA loopback or a PulseAudio null sink
on Linux), each driven over its TCP host interface by a scripted host.

  interop.py --a cpp --b cf --cpp build/release/apps/ardop-tnc/ardop-tnc \
             --cf ~/ardop/ardopcf --device "BlackHole 2ch" arq --bw 500MAX

Cases:
  arq   A calls B (ARQCALL); data both ways; A disconnects.
  fec   A sends FEC (FECSEND); B receives it.
  ping  A pings B (PING); A expects PINGACK.

Each TNC logs to <logdir>/<role>-<kind>.log.  Exit status 0 on PASS.
"""
import argparse
import os
import socket
import subprocess
import sys
import time

p = argparse.ArgumentParser()
p.add_argument("--a", choices=["cpp", "cf"], default="cpp")
p.add_argument("--b", choices=["cpp", "cf"], default="cf")
p.add_argument("--cpp", default="build/release/apps/ardop-tnc/ardop-tnc")
p.add_argument("--cf", default="ardopcf")
p.add_argument("--device", default="BlackHole 2ch", help="capture and playback device for both TNCs")
p.add_argument("--cf-device", help="ardopcf's name for the device, if different")
for _side in ("a", "b"):
    for _d in ("rx", "tx"):
        p.add_argument(f"--{_side}-{_d}", help=f"TNC {_side.upper()}'s {_d} device, instead of --device "
                       "(ardopcf's name; e.g. ALSA loopback subdevices wired A tx -> B rx, B tx -> A rx)")
        p.add_argument(f"--{_side}-{_d}-cpp", help="ardop-tnc's name for it, if different")
p.add_argument("--cpp-args", default="", help="extra ardop-tnc arguments, e.g. \"--audio-backend alsa\"")
p.add_argument("--cf-args", default="", help="extra ardopcf arguments, e.g. \"-w\" (WAVs of what it receives)")
p.add_argument("--logdir", default=".")
p.add_argument("--port", type=int, default=18515, help="A's command port; B's is port + 10")
p.add_argument("--bytes", type=int, default=1200, help="ARQ/FEC payload size")
p.add_argument("case", choices=["arq", "fec", "ping"])
p.add_argument("--bw", default="500MAX", help="ARQBW for both sides")
p.add_argument("--fecmode", default="4FSK.500.50S")
p.add_argument("--timeout", type=float, default=180)
p.add_argument("--disc-mid", action="store_true",
               help="arq: A disconnects as soon as some of B's data has arrived, so A (the IRS) answers "
                    "B's next data frame with DISC")
args = p.parse_args()
for _opt in ("cpp", "cf", "logdir", "workdir"):  # the TNCs run in their log directories
    _v = getattr(args, _opt, None)
    if _v and (os.sep in _v or _opt.endswith("dir")):
        setattr(args, _opt, os.path.abspath(os.path.expanduser(_v)))

CALL = {"A": "W1AW", "B": "K1ABC"}


def device(role, d, kind):
    side = role.lower()
    name = getattr(args, f"{side}_{d}")
    if kind == "cpp":
        return getattr(args, f"{side}_{d}_cpp") or name or args.device
    return name or args.cf_device or args.device


def launch(role, kind, port):
    log = os.path.join(args.logdir, f"{role}-{kind}.log")
    rx, tx = device(role, "rx", kind), device(role, "tx", kind)
    if kind == "cpp":
        cmd = [args.cpp, "--port", str(port), "--capture", rx, "--playback", tx, "--log", log] + args.cpp_args.split()
        return subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT), log
    out = open(log, "w")
    cmd = [args.cf, str(port), rx, tx, "-m", "-G", "0", "-l", args.logdir] + args.cf_args.split()
    return subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT, cwd=args.logdir), log


class Host:
    def __init__(self, role, kind, port):
        self.role, self.kind = role, kind
        for _ in range(100):
            try:
                self.cmd = socket.create_connection(("127.0.0.1", port))
                self.data = socket.create_connection(("127.0.0.1", port + 1))
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise SystemExit(f"{role}: cannot connect to port {port}")
        self.cmd.setblocking(False)
        self.data.setblocking(False)
        self.lines, self.buf, self.rx = [], b"", b""

    def send(self, text):
        print(f"  {self.role} <- {text}")
        self.cmd.sendall(text.encode() + b"\r")

    def senddata(self, b):
        self.data.sendall(len(b).to_bytes(2, "big") + b)

    def pump(self):
        for s, attr in ((self.cmd, "buf"), (self.data, "rx")):
            try:
                chunk = s.recv(65536)
                setattr(self, attr, getattr(self, attr) + chunk)
            except BlockingIOError:
                pass
        while b"\r" in self.buf:
            line, self.buf = self.buf.split(b"\r", 1)
            text = line.decode(errors="replace")
            self.lines.append(text)
            if not text.startswith("BUFFER"):
                print(f"  {self.role} -> {text}")

    def blocks(self, tag):
        out, i = b"", 0
        while i + 2 <= len(self.rx):
            n = int.from_bytes(self.rx[i:i + 2], "big")
            blk = self.rx[i + 2:i + 2 + n]
            if len(blk) < n:
                break
            if blk.startswith(tag):
                out += blk[3:]
            i += 2 + n
        return out

    def saw(self, prefix):
        return any(l.startswith(prefix) for l in self.lines)


procs = {"A": launch("A", args.a, args.port), "B": launch("B", args.b, args.port + 10)}
time.sleep(1.0)
A = Host("A", args.a, args.port)
B = Host("B", args.b, args.port + 10)
hosts = (A, B)


def wait(pred, secs, what):
    end = time.time() + secs
    while time.time() < end:
        for h in hosts:
            h.pump()
        if pred():
            return True
        time.sleep(0.02)
    print("TIMEOUT waiting for", what)
    return False


def payload(seed, n):
    text = f"Interop {seed}: the quick brown fox jumps over the lazy dog 0123456789. "
    return (text * (n // len(text) + 1)).encode()[:n]


ok = True
t0 = time.time()
for h in hosts:
    h.send(f"MYCALL {CALL[h.role]}")
    h.send("PROTOCOLMODE " + ("ARQ" if args.case in ("arq", "ping") else "FEC"))
    h.send(f"ARQBW {args.bw}")
    h.send("LISTEN TRUE")
    h.send("CODEC TRUE")
# ardop-tnc answers CODEC NOW TRUE; ardopcf opens its devices at start.
ok &= wait(lambda: all(h.saw("CODEC NOW TRUE") or h.kind == "cf" for h in hosts), 10, "codec")
time.sleep(1.0)

if args.case == "arq":
    a_msg, b_msg = payload("A->B", args.bytes), payload("B->A", args.bytes // 2)
    A.senddata(a_msg)
    t0 = time.time()
    A.send(f"ARQCALL {CALL['B']} 5")
    ok &= wait(lambda: A.saw(f"CONNECTED {CALL['B']}") and B.saw(f"CONNECTED {CALL['A']}"), 60, "CONNECTED")
    print(f"connected after {time.time() - t0:.1f} s")
    # The answering host queues its data once connected (ardopcf drops what
    # was queued before the call).
    B.senddata(b_msg)
    if args.disc_mid:
        # B still has data queued: A's DISC goes out in place of an ACK.
        ok &= wait(lambda: 0 < len(A.blocks(b"ARQ")) < len(b_msg), args.timeout, "B's first data")
        print(f"B->A {len(A.blocks(b'ARQ'))}/{len(b_msg)} when A disconnects after {time.time() - t0:.1f} s")
    else:
        ok &= wait(lambda: B.blocks(b"ARQ") == a_msg and A.blocks(b"ARQ") == b_msg, args.timeout, "data")
        print(f"data after {time.time() - t0:.1f} s: A->B {len(B.blocks(b'ARQ'))}/{len(a_msg)} intact "
              f"{B.blocks(b'ARQ') == a_msg}; B->A {len(A.blocks(b'ARQ'))}/{len(b_msg)} intact "
              f"{A.blocks(b'ARQ') == b_msg}")
    A.send("DISCONNECT")
    ok &= wait(lambda: A.saw("DISCONNECTED") and B.saw("DISCONNECTED"), 60, "DISCONNECTED")
    print(f"disconnected after {time.time() - t0:.1f} s")
elif args.case == "fec":
    msg = payload("FEC", args.bytes)
    A.send(f"FECMODE {args.fecmode}")
    A.send("FECREPEATS 1")
    A.senddata(msg)
    # The data port is a separate connection: FECSEND only once the TNC
    # reports the data queued, or it sends nothing.
    ok &= wait(lambda: A.saw(f"BUFFER {len(msg)}"), 10, "BUFFER")
    t0 = time.time()
    A.send("FECSEND TRUE")
    ok &= wait(lambda: B.blocks(b"FEC") == msg, args.timeout, "FEC data")
    got = B.blocks(b"FEC")
    print(f"FEC {args.fecmode}: {len(got)}/{len(msg)} bytes after {time.time() - t0:.1f} s, intact {got == msg}")
    wait(lambda: A.saw("NEWSTATE DISC") or A.saw("NEWSTATE IDLE"), 30, "A idle")
elif args.case == "ping":
    A.send(f"PING {CALL['B']} 3")
    ok &= wait(lambda: A.saw("PINGACK"), 60, "PINGACK")
    ok &= wait(lambda: B.saw(f"PING {CALL['A']}>{CALL['B']} "), 5, "PING at B")

for h in hosts:
    try:
        h.send("CLOSE")
    except OSError:
        pass
for role, (proc, log) in procs.items():
    try:
        proc.wait(5)
    except subprocess.TimeoutExpired:
        proc.terminate()
        try:
            proc.wait(3)
        except subprocess.TimeoutExpired:
            proc.kill()
print("RESULT", f"{args.a}->{args.b}", args.case + (" disc-mid" if args.disc_mid else ""), args.bw if args.case == "arq" else args.fecmode,
      "PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
