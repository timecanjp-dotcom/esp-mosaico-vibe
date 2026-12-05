#!/bin/bash
# Run in the Mac's Terminal when this agent's shell cannot download dependencies.
# Downloads official pinned sources, builds locally, and NEVER flashes a device.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
mkdir -p .codex-runs/iphone-screen
TASK_LOG="$TASK_ROOT/.codex-runs/iphone-screen/setup-$(date +%Y%m%d-%H%M%S).log"
echo "Saving setup output to: $TASK_LOG"
exec > >(tee "$TASK_LOG") 2>&1
trap 'TASK_EXIT=$?; if [ "$TASK_EXIT" -ne 0 ]; then echo "Setup stopped (exit $TASK_EXIT). Log: $TASK_LOG"; fi' EXIT
TASK_PYTHON=""
for candidate in python3.13 python3.12 python3.11 python3.10 python3; do
    if command -v "$candidate" >/dev/null 2>&1 &&
       "$candidate" -c 'import sys;sys.exit(0 if sys.version_info >= (3,10) else 1)' 2>/dev/null; then
        TASK_PYTHON="$(command -v "$candidate")"
        break
    fi
done
if [ -z "$TASK_PYTHON" ]; then
    echo 'Python 3.10+ is required; Python 3.12 or 3.13 is suitable.'
    echo 'Install from https://www.python.org/downloads/macos/ and rerun this script.'
    exit 3
fi
"$TASK_PYTHON" --version
# Test access before changing snapshot directories.
git ls-remote https://github.com/esp-mosaico/esp-mosaico-utils.git HEAD >/dev/null
mkdir -p .tools
TASK_STAMP="$(date +%Y%m%d-%H%M%S)"
checkout_pinned() {
    local destination="$1" remote="$2" revision="$3"
    if [ -e "$destination" ] && [ ! -e "$destination/.git" ]; then
        local backup="${destination}.snapshot-${TASK_STAMP}"
        if [ -e "$backup" ]; then echo "Backup already exists: $backup"; exit 4; fi
        mv "$destination" "$backup"
        echo "Preserved source snapshot: $backup"
    fi
    if [ ! -e "$destination/.git" ]; then
        git clone --no-checkout "$remote" "$destination"
        git -C "$destination" checkout --detach "$revision"
    fi
    local actual
    actual="$(git -C "$destination" rev-parse HEAD)"
    if [ "$actual" != "$revision" ]; then
        echo "Revision mismatch: $destination ($actual). Existing checkout preserved."
        exit 4
    fi
    git -C "$destination" submodule update --init --recursive
    if [ -n "$(git -C "$destination" status --porcelain)" ]; then
        echo "Checkout is not clean: $destination. Existing changes preserved."
        exit 4
    fi
    if git -C "$destination" submodule status --recursive | grep -Eq '^[+U-]'; then
        echo "Submodule verification failed: $destination"
        exit 4
    fi
}
checkout_pinned submodule/esp-mosaico-utils https://github.com/esp-mosaico/esp-mosaico-utils.git be151ae047014e79a9c7ae0092dd203844499003
checkout_pinned submodule/esp-mosaico-bsp https://github.com/esp-mosaico/esp-mosaico-bsp.git 5f88b91e1be055d1d3674364123b2779a1758377
checkout_pinned .tools/esp-idf-7b9cc1ac https://github.com/espressif/esp-idf.git 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe
if [ ! -x .tools/host-python/bin/python ]; then
    "$TASK_PYTHON" -m venv .tools/host-python
fi
source .tools/host-python/bin/activate
python -m pip install --upgrade pip
python -m pip install cmake ninja certifi
# Python.org's framework install does not always have OpenSSL root certificates
# configured. Use certifi only for this setup session; never disable TLS checks.
export SSL_CERT_FILE="$(python -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
"$IDF_PATH/install.sh" esp32s31
source "$IDF_PATH/export.sh"
if [ ! -d projects/iphone_screen ]; then
    python development/iphone-screen/tools/prepare_receiver.py
else
    echo 'Keeping existing projects/iphone_screen; not overwriting its sources.'
fi
TASK_RUNNER="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
python "$TASK_RUNNER" --project projects/iphone_screen doctor
python "$TASK_RUNNER" --project projects/iphone_screen build
echo 'Firmware build finished. No device was flashed. Keep the build logs for review.'
