#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
exec "$TASK_ROOT/.tools/host-python/bin/python" -u \
    development/app-container/tools/diagnose_mirror_launch_macos.py "$@"
