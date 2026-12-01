#!/bin/sh
# run_bounded.sh SECONDS LOGFILE -- cmd args...
# Запуск в foreground: SDL/macOS ломается, если бинарник ушёл в background (&).
set -u
if [ $# -lt 3 ]; then
    echo "usage: run_bounded.sh SECONDS LOGFILE -- cmd..." >&2
    exit 2
fi
limit=$1
LOG=$2
shift 2
[ "$1" = "--" ] || { echo "run_bounded: missing --" >&2; exit 2; }
shift
: >"$LOG"
# On timeout kill the game itself (it may ignore TERM), then this shell.
# Killing only the shell leaves the game running as an orphan.
main=$$
(
    me=$(sh -c 'echo $PPID')
    sleep "$limit"
    for sig in TERM KILL; do
        for p in $(pgrep -P "$main"); do [ "$p" = "$me" ] || kill -"$sig" "$p" 2>/dev/null; done
        sleep 2
    done
    kill -TERM "$main" 2>/dev/null
) &
killer=$!
set +e
"$@" >>"$LOG" 2>&1
status=$?
kill "$killer" 2>/dev/null
wait "$killer" 2>/dev/null
if [ "$status" -eq 143 ] || [ "$status" -eq 137 ]; then
    exit 0
fi
exit "$status"
