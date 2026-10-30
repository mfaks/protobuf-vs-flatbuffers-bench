#!/bin/sh
# Start the server, wait until /health answers, run the client against it, then stop the server.
# Usage: sh scripts/roundtrip.sh <build-dir> [port]
set -eu

build_dir=${1:?usage: roundtrip.sh <build-dir> [port]}
port=${2:-18080}
log=$(mktemp)

"$build_dir/telemetry_server" "$port" 127.0.0.1 >"$log" 2>&1 &
server_pid=$!
trap 'kill "$server_pid" 2>/dev/null || true' EXIT

ready=0
for _ in $(seq 1 50); do
    if curl -fs "http://127.0.0.1:$port/health" >/dev/null; then
        ready=1
        break
    fi
    sleep 0.2
done

if [ "$ready" -ne 1 ] || ! "$build_dir/telemetry_client" "http://127.0.0.1:$port"; then
    echo "Roundtrip failed. Server log:"
    cat "$log"
    exit 1
fi
echo "Client checks passed"
