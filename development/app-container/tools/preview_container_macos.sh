#!/bin/bash
# Native UI preview only. No device connection, installation or Flash writes.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
run_preview() {
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
export GSPC_CACHE_DIR="$TASK_ROOT/.tools/gsp/gspc-0.6.1"
export GSP_SIM_CACHE_DIR="$TASK_ROOT/.tools/gsp/sim-1.5.1"
TASK_FETCH="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/tools/gsp-sim/fetch_gspc.py"
GSPC_EXECUTABLE="$("$TASK_PYTHON" "$TASK_FETCH" --pinned)"
GSP_SIM_EXECUTABLE="$("$TASK_PYTHON" "$TASK_FETCH" --sim --pinned)"
export GSPC_EXECUTABLE GSP_SIM_EXECUTABLE
if [ "${1:-}" = "--check" ]; then
    "$TASK_PYTHON" development/app-container/tools/check_shell_ui.py \
        --output "$TASK_ROOT/.codex-runs/app-container/ui-check-$(date +%Y%m%d-%H%M%S)" "${@:2}"
    return
fi
"$TASK_PYTHON" mosaico.py project sim --project projects/mosaico_shell \
    --headless --duration 3
echo '原生预览完成。请告知我，我会检查编译和模拟器记录。'
}
mkdir -p "$TASK_ROOT/.codex-runs/app-container"
TASK_PREVIEW_LOG="$(mktemp "$TASK_ROOT/.codex-runs/app-container/preview-$(date +%Y%m%d-%H%M%S)-XXXXXX")"
mv "$TASK_PREVIEW_LOG" "${TASK_PREVIEW_LOG}.log"
TASK_PREVIEW_LOG="${TASK_PREVIEW_LOG}.log"
echo "预览记录：$TASK_PREVIEW_LOG"
run_preview "$@" 2>&1 | tee "$TASK_PREVIEW_LOG"
