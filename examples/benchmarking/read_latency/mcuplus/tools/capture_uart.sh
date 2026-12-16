#!/usr/bin/env bash
#
# Capture the PRU read latency benchmark output from a UART into a log file.
#
# Stops on its own once the app prints "Benchmark complete!" (or on timeout),
# strips carriage returns and echoes the output live. The port is read with a
# plain cat so no bytes are lost to a slow per-line consumer.
#
# Usage:
#   capture_uart.sh [-p PORT] [-b BAUD] [-t TIMEOUT_SEC] [-o OUTFILE] [-e END_MARKER]
#
# Examples:
#   capture_uart.sh                       # auto-pick the XDS110 application UART
#   capture_uart.sh -p /dev/ttyACM4       # use the other XDS110 port
#   capture_uart.sh -o ~/baseline.log     # choose the output file
#
# Start this BEFORE running/resetting the app so the banner is not missed.

set -u

PORT=""
BAUD=115200
TIMEOUT_SEC=1800
OUTFILE=""
END_MARKER="Benchmark complete!"

usage() { sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }

while getopts "p:b:t:o:e:h" opt; do
    case "$opt" in
        p) PORT="$OPTARG" ;;
        b) BAUD="$OPTARG" ;;
        t) TIMEOUT_SEC="$OPTARG" ;;
        o) OUTFILE="$OPTARG" ;;
        e) END_MARKER="$OPTARG" ;;
        h) usage 0 ;;
        *) usage 1 ;;
    esac
done

# Default port: XDS110 application UART (-if00). Use -p for the other one.
if [ -z "$PORT" ]; then
    PORT=$(ls /dev/serial/by-id/*XDS110*-if00 2>/dev/null | head -n 1)
    if [ -z "$PORT" ]; then
        echo "error: no XDS110 UART found under /dev/serial/by-id, pass -p PORT" >&2
        exit 1
    fi
fi
if [ ! -c "$PORT" ]; then
    echo "error: $PORT is not a character device" >&2
    exit 1
fi

[ -n "$OUTFILE" ] || OUTFILE="$HOME/pru_bench_$(date +%Y%m%d_%H%M%S).log"

# Fail early if another program (CCS terminal, screen, ...) holds the port.
if command -v fuser >/dev/null 2>&1 && fuser "$PORT" >/dev/null 2>&1; then
    echo "error: $PORT is in use by another program (CCS terminal view, screen, ...)" >&2
    exit 1
fi

stty -F "$PORT" "$BAUD" raw -echo -echoe -echok -crtscts cs8 -cstopb -parenb || exit 1

echo "port    : $PORT @ $BAUD"
echo "output  : $OUTFILE"
echo "stop on : \"$END_MARKER\" or ${TIMEOUT_SEC}s timeout"
echo "waiting for data... (start or reset the app now)"
echo "----------------------------------------"

RAWFILE="$OUTFILE.raw"
: > "$RAWFILE" || exit 1

# Capture path is a bare cat straight into a file: no per-line processing, so the
# kernel serial buffer cannot overflow while we wait on slow consumers.
cat "$PORT" > "$RAWFILE" &
CAT_PID=$!
# Live view (CR stripped); exits on its own when cat is gone.
tail -n +1 -f --pid="$CAT_PID" "$RAWFILE" 2>/dev/null | tr -d '\r' &
VIEW_PID=$!
trap 'kill "$CAT_PID" 2>/dev/null' INT TERM

deadline=$(( SECONDS + TIMEOUT_SEC ))
found=0
while [ "$SECONDS" -lt "$deadline" ] && kill -0 "$CAT_PID" 2>/dev/null; do
    if grep -qF -- "$END_MARKER" "$RAWFILE"; then
        found=1
        sleep 1     # let trailing bytes land
        break
    fi
    sleep 1
done

kill "$CAT_PID" 2>/dev/null
wait "$CAT_PID" "$VIEW_PID" 2>/dev/null

tr -d '\r' < "$RAWFILE" > "$OUTFILE" && rm -f "$RAWFILE"

echo "----------------------------------------"
if [ "$found" -eq 1 ]; then
    echo "done: end marker seen, $(wc -l < "$OUTFILE") lines saved to $OUTFILE"
else
    echo "timeout/abort: end marker not seen, $(wc -l < "$OUTFILE") lines saved to $OUTFILE" >&2
    exit 2
fi
