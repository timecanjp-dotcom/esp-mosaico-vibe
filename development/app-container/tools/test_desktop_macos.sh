#!/bin/bash
# Temporary hardware test, followed by restoration of the exact working bundle.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
export GSPC_EXECUTABLE="$TASK_ROOT/.tools/gsp/gspc-0.6.1/gspc"
[ "$(git -C "$IDF_PATH" rev-parse HEAD)" = '7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe' ]
"$TASK_PYTHON" development/app-container/tools/test_desktop_device.py
