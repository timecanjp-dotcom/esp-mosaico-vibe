#!/bin/bash
# Keep the camera screen open while collecting read-only device evidence.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
exec bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" \
    python -u "$TASK_ROOT/projects/light_camera/tools/diagnose_camera_preview_macos.py"
