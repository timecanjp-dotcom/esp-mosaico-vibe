#!/bin/bash
# Installs the receiver on the single explicitly verified Mosaico board.
# Do not rerun after an ambiguous/unfinished update; inspect operation logs first.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
TASK_DEVICE='4553502d4952495301001c2904d08c56'
TASK_RUN="$TASK_ROOT/.codex-runs/iphone-screen/install-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$TASK_RUN"
echo "Installation evidence: $TASK_RUN"
exec > >(tee "$TASK_RUN/run.log") 2>&1
trap 'TASK_EXIT=$?; if [ "$TASK_EXIT" -ne 0 ]; then echo "Installation stopped (exit $TASK_EXIT). Do not retry an unknown update; keep logs in $TASK_RUN."; fi' EXIT
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
"$TASK_PYTHON" mosaico.py iris status --all --json
"$TASK_PYTHON" mosaico.py iris device-status --inventory --json --project projects/iphone_screen --device-id "$TASK_DEVICE" > "$TASK_RUN/before.json"
"$TASK_PYTHON" - "$TASK_RUN/before.json" "$TASK_DEVICE" <<'PY'
import json, sys
result=json.load(open(sys.argv[1])); d=result.get('device', {})
assert result.get('ok') is True, result
assert d.get('device_id') == sys.argv[2], 'Device identity mismatch'
assert d.get('chip_target') == 'esp32s31' and d.get('board_id') == 'esp-mosaico', 'Wrong hardware'
assert d.get('product_contract') == 'esp-mosaico/v2' and d.get('recovery_abi') == 2, 'Incompatible contract'
assert d.get('firmware_mode') in ('normal', 'recovery'), 'Unknown firmware state'
assert not d.get('queue', {}).get('running'), 'An operation is already running'
print('Verified target:', d['device_id'], 'current application:', d.get('project_name'))
print('Installing iphone_screen will replace the current application.')
PY
"$TASK_PYTHON" mosaico.py iris logs --snapshot --json --project projects/iphone_screen --device-id "$TASK_DEVICE" > "$TASK_RUN/before-logs.json"
"$TASK_PYTHON" mosaico.py iris crash --archive --json --project projects/iphone_screen --device-id "$TASK_DEVICE" > "$TASK_RUN/before-crash.json"
# New application: System Update, with unchanged retained partition prefix.
# Product CLI handles compatibility checks, Vibe Mode transition and update tracking.
"$TASK_PYTHON" mosaico.py iris system-update --project projects/iphone_screen --device-id "$TASK_DEVICE" --json > "$TASK_RUN/update.json"
"$TASK_PYTHON" mosaico.py iris device-status --inventory --json --project projects/iphone_screen --device-id "$TASK_DEVICE" > "$TASK_RUN/after.json"
"$TASK_PYTHON" mosaico.py iris logs --snapshot --json --project projects/iphone_screen --device-id "$TASK_DEVICE" > "$TASK_RUN/after-logs.json"
"$TASK_PYTHON" - "$TASK_RUN/before.json" "$TASK_RUN/after.json" "$TASK_DEVICE" <<'PY'
import json, sys
before=json.load(open(sys.argv[1]))['device']
result=json.load(open(sys.argv[2])); after=result.get('device', {})
assert result.get('ok') is True, result
assert after.get('device_id') == sys.argv[3], 'Device identity changed'
assert after.get('project_name') == 'iphone_screen', 'Receiver application is not running'
assert after.get('firmware_mode') == 'normal', 'Device has not returned to normal application'
assert after.get('boot_id_text', str(after.get('boot_id'))) != before.get('boot_id_text', str(before.get('boot_id'))), 'No new boot observed'
print('Receiver startup verified on the intended board. Screen mirroring is not yet tested.')
print('On iPhone, look for Wi-Fi Mosaico-Screen; password 88888888.')
PY
