#!/bin/bash
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
# Build must succeed before any device write. Existing installer preserves
# identity, partition prefix, logs and crash records via the product CLI.
bash "$TASK_ROOT/development/iphone-screen/tools/build_macos.sh"
bash "$TASK_ROOT/development/iphone-screen/tools/install_receiver_macos.sh"
