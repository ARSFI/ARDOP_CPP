#!/bin/bash
# Interop matrix on Linux over snd-aloop: ardop-tnc (cpp) and ardopcf (cf),
# then Pat peer-to-peer.  Expects, under $ROOT (default ~/ardop-interop):
#   build-cpp/apps/ardop-tnc/ardop-tnc, ardopcf-src/build/linux/ardopcf,
#   ardop-cpp/tools/interop/, Pat on PATH, and ~/.asoundrc defining
#   ardopA_tx/ardopA_rx/ardopB_tx/ardopB_rx ("ARDOP A TX" ...) as
#   loopback subdevices wired A tx -> B rx, B tx -> A rx (see README.md).
# Results: $ROOT/runs/<name>/results.txt, one RESULT line per case.
ROOT=${ROOT:-~/ardop-interop}
NAME=${1:-matrix}
cd "$ROOT" || exit 1
R=$ROOT/runs/$NAME
rm -rf "$R"; mkdir -p "$R"; : > "$R/results.txt"
CPP=$ROOT/build-cpp/apps/ardop-tnc/ardop-tnc
CF=$ROOT/ardopcf-src/build/linux/ardopcf
T=$ROOT/ardop-cpp/tools/interop
DEV=(--a-rx ardopA_rx --a-tx ardopA_tx --b-rx ardopB_rx --b-tx ardopB_tx
     --a-rx-cpp "ARDOP A RX" --a-tx-cpp "ARDOP A TX" --b-rx-cpp "ARDOP B RX" --b-tx-cpp "ARDOP B TX")
quiet() { pkill -x ardop-tnc; pkill -x ardopcf; sleep 1; }
run() {
    local name=$1; shift; mkdir -p "$R/$name"; quiet
    python3 "$T/interop.py" --cpp "$CPP" --cpp-args "--audio-backend alsa" --cf "$CF" "${DEV[@]}" \
        --logdir "$R/$name" "$@" > "$R/$name/host.txt" 2>&1
    tail -1 "$R/$name/host.txt" >> "$R/results.txt"
    grep -E "^(connected|data|disconnected|FEC|B->A) " "$R/$name/host.txt" | sed 's/^/    /' >> "$R/results.txt"
}
pat() {
    local name=$1; shift; quiet
    python3 "$T/pat_p2p.py" --cpp "$CPP" --cpp-args "--audio-backend alsa" --cf "$CF" "${DEV[@]}" \
        --workdir "$R/$name" "$@" > "$R/$name.txt" 2>&1
    mv "$R/$name.txt" "$R/$name/host.txt" 2>/dev/null
    tail -1 "$R/$name/host.txt" >> "$R/results.txt"
    grep -E "^(pat connect exit|K1ABC inbox|W1AW inbox)" "$R/$name/host.txt" | sed 's/^/    /' >> "$R/results.txt"
}

case "${CASES:-all}" in
all|arq)
    for bw in 500MAX 200MAX 1000MAX 2000MAX; do
        run arq-cpp-cf-$bw --a cpp --b cf arq --bw $bw --timeout 300
        run arq-cf-cpp-$bw --a cf --b cpp arq --bw $bw --timeout 300
    done ;;&
all|disc)
    # Both TNCs record, for ardop-decode if the DISC goes missing.
    for i in 1 2 3; do
        run disc-cpp-cf-2000MAX-$i --a cpp --b cf --cf-args=-w \
            --cpp-args="--audio-backend alsa --write-wav $R/disc-cpp-cf-2000MAX-$i/cppwav" arq --bw 2000MAX --timeout 300
    done ;;&
all|discmid)
    # A disconnects while B is still sending, so A's DISC answers a data
    # frame (the case ardopcf on macOS sometimes misses; docs/INTEROP.md).
    for i in 1 2 3; do
        for pair in "cpp cf" "cf cpp"; do
            set -- $pair; n=discmid-$1-$2-2000MAX-$i
            run $n --a $1 --b $2 --cf-args=-w --cpp-args="--audio-backend alsa --write-wav $R/$n/cppwav" \
                arq --disc-mid --bytes 2400 --bw 2000MAX --timeout 300
        done
    done ;;&
all|fec)
    for m in 4FSK.500.50S 4PSK.500.100 8PSK.1000.100 16QAM.2000.100 4FSK.200.50S; do
        run fec-cpp-cf-$m --a cpp --b cf fec --fecmode $m --bytes 400 --timeout 300
        run fec-cf-cpp-$m --a cf --b cpp fec --fecmode $m --bytes 400 --timeout 300
    done ;;&
all|ping)
    run ping-cpp-cf --a cpp --b cf ping
    run ping-cf-cpp --a cf --b cpp ping ;;&
all|pat)
    for pair in "cpp cf" "cf cpp" "cpp cpp" "cf cf"; do
        set -- $pair
        pat pat-$1-$2 --a $1 --b $2
    done ;;
esac
quiet
echo "MATRIX DONE" >> "$R/results.txt"
