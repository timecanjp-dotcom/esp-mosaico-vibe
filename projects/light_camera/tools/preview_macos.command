#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TASK_OUTPUT="$TASK_ROOT/projects/light_camera/.codex-runs/preview-$(date +%Y%m%d-%H%M%S)-$$"
mkdir -p "$TASK_OUTPUT"
export CAMERA_SIM_OUTPUT="$TASK_OUTPUT/photos"
export CAMERA_SIM_STATE="$TASK_OUTPUT/state.json"
exec bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" python "$TASK_ROOT/mosaico.py" project sim --project "$TASK_ROOT/projects/light_camera" --interactive
