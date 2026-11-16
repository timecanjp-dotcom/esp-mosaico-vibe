#!/bin/bash
# BUILD ONLY. No device connection, firmware update or package installation.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TASK_ENV="$TASK_ROOT/projects/light_camera/tools/env_macos.sh"
TASK_RUNNER="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
bash "$TASK_ENV" python "$TASK_RUNNER" --project "$TASK_ROOT/projects/mosaico_shell" doctor
bash "$TASK_ENV" python "$TASK_RUNNER" --project "$TASK_ROOT/projects/mosaico_shell" build
bash "$TASK_ENV" python "$TASK_ROOT/development/app-container/tools/check_storage_layout.py"
