#!/bin/bash
# BUILD ONLY. No device connection, firmware update or package installation.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TASK_ENV="$TASK_ROOT/projects/light_camera/tools/env_macos.sh"
TASK_RUNNER="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
export MOSAICO_OFFLINE_DEPS=1
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/prepare_offline_dependencies.py"
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/run_checks.py"
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/test_external_keys.py"
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/test_camera_startup.py"
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/test_desktop_grid.py"
bash "$TASK_ENV" python "$TASK_ROOT/projects/light_camera/tools/configure_container_profile.py"
bash "$TASK_ENV" python "$TASK_RUNNER" --project "$TASK_ROOT/projects/mosaico_shell" doctor
bash "$TASK_ENV" python "$TASK_RUNNER" --project "$TASK_ROOT/projects/mosaico_shell" build
bash "$TASK_ENV" python "$TASK_ROOT/development/app-container/tools/check_storage_layout.py"

echo '相机配套容器构建通过。尚未更新开发板；请保留本次 result/log 及产物供检查。'
