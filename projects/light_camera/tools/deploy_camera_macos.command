#!/bin/bash
# Upgrade verified container code and install camera V3; preserve layout/data.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
exec bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" \
    python -u "$TASK_ROOT/projects/light_camera/tools/deploy_camera_macos.py" "$@"
