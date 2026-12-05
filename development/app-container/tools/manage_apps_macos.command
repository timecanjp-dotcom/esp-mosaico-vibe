#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
exec "$TASK_PYTHON" -u development/app-container/tools/manage_apps_macos.py "$@"
