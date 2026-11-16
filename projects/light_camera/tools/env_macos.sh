#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$TASK_ROOT"
TASK_IDF_DEFAULT="$TASK_ROOT/.camera-tools/idf-camera"
[ -d "$TASK_IDF_DEFAULT" ] || TASK_IDF_DEFAULT="$TASK_ROOT/.camera-tools/esp-idf-7b9cc1ac"
export IDF_PATH="${IDF_PATH:-$TASK_IDF_DEFAULT}"
TASK_TOOLS_DEFAULT="$TASK_ROOT/.camera-tools/tools-camera"
[ -d "$TASK_TOOLS_DEFAULT" ] || TASK_TOOLS_DEFAULT="$TASK_ROOT/.camera-tools/espressif"
export IDF_TOOLS_PATH="${IDF_TOOLS_PATH:-$TASK_TOOLS_DEFAULT}"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
export GSPC_EXECUTABLE="$TASK_ROOT/.tools/gsp/gspc-0.6.1/gspc"
export GSP_SIM_EXECUTABLE="$TASK_ROOT/.tools/gsp/sim-1.5.1/sim"
export ESP_GSP_COMPONENT_DIR="$TASK_ROOT/projects/mosaico_shell/managed_components/espressif__esp-gsp"
export SSL_CERT_FILE="$("$TASK_ROOT/.tools/host-python/bin/python" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
[ "$(git -C "$IDF_PATH" rev-parse HEAD)" = '7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe' ]
if [ "$#" -eq 0 ]; then
    echo 'Usage: bash projects/light_camera/tools/env_macos.sh <command> [args...]'
    exit 2
fi
exec "$@"
