#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
export GSPC_EXECUTABLE="$TASK_ROOT/.tools/gsp/gspc-0.6.1/gspc"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
echo '编译内存分配修复；保留已有映屏 App 与应用存储……'
if ! bash development/app-container/tools/build_container_macos.sh; then
    echo '编译未通过：本次没有更新开发板，板上仍是原固件。请把最后的错误信息反馈给我。' >&2
    exit 1
fi
echo '更新宿主后自动启动一次，归档每个阶段的错误码……'
exec "$TASK_PYTHON" -u development/app-container/tools/deploy_mirror_app_macos.py \
    --keep-existing --verify-start
