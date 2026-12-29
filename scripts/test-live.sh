#!/usr/bin/env bash
# Run the seven-profile comparison against a host-supplied GGUF and llama-server.
set -euo pipefail
cd "$(dirname "$0")/.."
model=${1:?Pass the absolute path to a local GGUF}
port=${2:-18080}
[[ "$port" =~ ^[1-9][0-9]{0,4}$ ]] && ((port <= 65535)) || exit 2
[[ -r "$model" && -x out/voices ]] || { echo "Check the model path and build out/voices first." >&2; exit 2; }
python3 - "$port" <<'PY'
import socket, sys
with socket.socket() as probe:
    probe.bind(("127.0.0.1", int(sys.argv[1])))
PY
"${LLAMA_SERVER:-llama-server}" -m "$model" --host 127.0.0.1 --port "$port" -c 4096 -t 2 -np 1 --jinja --seed 42 >out/llama.log 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" || true' EXIT
for ((i=0;i<120;i++)); do
    kill -0 "$pid" 2>/dev/null || break
    if curl --noproxy '*' --max-time 1 -fs "http://127.0.0.1:$port/health" >/dev/null; then
        python3 scripts/compare.py --port "$port" --model "$(basename "$model")" --save out/capture
        exit 0
    fi
    sleep 1
done
echo "Model failed to start. See out/llama.log" >&2
exit 1
