#!/bin/bash
# Product CLI discovery/identity only; never installs firmware or takes over owners.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
mkdir -p .codex-runs/iphone-screen
TASK_LOG="$TASK_ROOT/.codex-runs/iphone-screen/device-$(date +%Y%m%d-%H%M%S).log"
echo "Device inspection log: $TASK_LOG"
exec > >(tee "$TASK_LOG") 2>&1
trap 'TASK_EXIT=$?; if [ "$TASK_EXIT" -ne 0 ]; then echo "Inspection stopped (exit $TASK_EXIT). Log: $TASK_LOG"; fi' EXIT
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
"$TASK_PYTHON" mosaico.py iris status --all --json
"$TASK_PYTHON" mosaico.py iris list --details --json --project projects/iphone_screen
# The CLI refuses ambiguity or a device owned by another project. Never force.
"$TASK_PYTHON" mosaico.py iris claim --json --project projects/iphone_screen
"$TASK_PYTHON" mosaico.py iris device-status --json --project projects/iphone_screen
