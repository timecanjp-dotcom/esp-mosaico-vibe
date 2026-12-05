#!/bin/bash
# Explicit user launch or local authorized CLI execution; no permission relay.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
exec "$TASK_PYTHON" -u development/app-container/tools/migrate_container_macos.py \
    --bundles "$TASK_ROOT/.codex-runs/app-container/ready-bundles-20261115-180537/verified.json"
