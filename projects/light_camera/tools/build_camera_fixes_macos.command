#!/bin/bash
# Validate real native pointer flows, then build; never contacts the board.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TASK_OUTPUT="$TASK_ROOT/projects/light_camera/.codex-runs/grid-input-$(date +%Y%m%d-%H%M%S)-$$"
bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" python \
    "$TASK_ROOT/development/app-container/tools/check_shell_ui.py" --case catalog --output "$TASK_OUTPUT"
bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" python \
    "$TASK_ROOT/development/app-container/tools/check_shell_ui.py" --case camera --output "$TASK_OUTPUT-camera"
bash "$TASK_ROOT/projects/light_camera/tools/env_macos.sh" python \
    "$TASK_ROOT/development/app-container/tools/check_shell_ui.py" --case camera-files --output "$TASK_OUTPUT-camera-files"
bash "$TASK_ROOT/projects/light_camera/tools/build_container_macos.command"
