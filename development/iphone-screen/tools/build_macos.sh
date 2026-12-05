#!/bin/bash
# Incremental firmware build only. No downloads/install/flash commands.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
mkdir -p .codex-runs/iphone-screen
TASK_LOG="$TASK_ROOT/.codex-runs/iphone-screen/build-$(date +%Y%m%d-%H%M%S).log"
echo "Build log: $TASK_LOG"
exec > >(tee "$TASK_LOG") 2>&1
trap 'TASK_EXIT=$?; if [ "$TASK_EXIT" -ne 0 ]; then echo "Build stopped (exit $TASK_EXIT). Log: $TASK_LOG"; fi' EXIT
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_REVISION="$(git -C "$IDF_PATH" rev-parse HEAD)"
if [ "$TASK_REVISION" != '7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe' ]; then
    echo 'Unexpected ESP-IDF revision; refusing to build.'
    exit 3
fi
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
TASK_RUNNER="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
"$TASK_PYTHON" "$TASK_RUNNER" --project projects/iphone_screen doctor
"$TASK_PYTHON" "$TASK_RUNNER" --project projects/iphone_screen build
