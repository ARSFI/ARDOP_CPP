#!/usr/bin/env bash
# ardop-tnc ends cleanly (Engine::shutdown, which releases PTT, then
# "Closed" in the log and exit 0) on SIGTERM and on SIGHUP, the terminal
# closing; and keeps running through SIGHUP under nohup.
#
#   signals_test.sh <path to ardop-tnc> <host port to use>
set -uo pipefail

tnc=${1:?usage: signals_test.sh <ardop-tnc> <port>}
port=${2:?usage: signals_test.sh <ardop-tnc> <port>}
work=$(mktemp -d)
pid=
trap '[[ -n $pid ]] && kill -KILL "$pid" 2> /dev/null; rm -rf "$work"' EXIT

failures=0
check() {  # check <description> <command...>
    local what=$1
    shift
    if "$@"; then echo "ok   $what"; else echo "FAIL $what"; failures=$((failures + 1)); fi
}

start() {  # start <log> [prefix command]: $pid, once the TNC has logged its version
    local log=$1
    shift
    "$@" "$tnc" --audio null --port "$port" --data-dir "$work" --log "$log" > /dev/null 2>&1 &
    pid=$!
    local i
    for i in $(seq 50); do
        [[ -s $log ]] && return 0
        sleep 0.1
    done
    return 1
}

ended() {  # ended: wait up to 5 s for $pid; its exit status in $status
    local i
    for i in $(seq 50); do
        if ! kill -0 "$pid" 2> /dev/null; then
            wait "$pid"
            status=$?
            pid=
            return 0
        fi
        sleep 0.1
    done
    return 1
}

for sig in TERM HUP; do
    log=$work/$sig.log
    check "starts (for SIG$sig)" start "$log"
    sleep 0.3
    kill -"$sig" "$pid"
    status=
    check "SIG$sig ends the TNC" ended
    check "  with exit status 0" test "${status:-}" = 0
    check "  after closing down" grep -q ' Closed$' "$log"
done

# nohup: SIGHUP is ignored and stays so.
log=$work/nohup.log
check "starts under nohup" start "$log" nohup
sleep 0.3
kill -HUP "$pid"
sleep 0.5
check "SIGHUP under nohup does not end it" kill -0 "$pid"
check "  nor close it down" bash -c "! grep -q ' Closed\$' '$log'"
kill -TERM "$pid"
status=
check "  and SIGTERM still does" ended
check "  with exit status 0" test "${status:-}" = 0

echo "$failures failed"
[[ $failures -eq 0 ]]
