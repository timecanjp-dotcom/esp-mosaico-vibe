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
echo '1/3 编译通用平台接口与独立映屏 App，并运行本地检查……'
bash development/app-container/tools/build_container_macos.sh
echo '2/3 检查桌面、视频画布及上滑退出……'
MOSAICO_SIM_API_TRANSPORT=tcp bash development/app-container/tools/preview_container_macos.sh --check
echo '3/3 更新容器接口并安装独立映屏 App；保留现有应用存储……'
exec "$TASK_PYTHON" -u development/app-container/tools/deploy_mirror_app_macos.py
