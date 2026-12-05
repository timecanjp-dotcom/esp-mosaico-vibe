#!/bin/bash
# Restore the immutable bundle saved before the failed loader probe.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
TASK_BACKUP="$TASK_ROOT/.codex-runs/app-container/probe-20261114-170329"
TASK_DEVICE=4553502d4952495301001c2904d08c56
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
TASK_RUN="$TASK_ROOT/.codex-runs/app-container/restore-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$TASK_RUN"
log() { printf '%s\n' "$*" | tee -a "$TASK_RUN/run.log"; }
log "恢复记录：$TASK_RUN"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
# Implicit project selection from cwd is supported with --bundle; explicit
# --project is forbidden by this CLI. Reuse current owner's Gateway.
cd "$TASK_ROOT/projects/mosaico_shell"
test -s "$TASK_BACKUP/restore.irisfw"
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris status --all --json > "$TASK_RUN/ownership.json"
# Resolve the failed update before starting any competing write.
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris operation-status 949f4b98-4398-456c-8998-73694876cb4c --json > "$TASK_RUN/failed-operation.json"
"$TASK_PYTHON" - "$TASK_RUN/failed-operation.json" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]))
# CLI versions may wrap the Gateway operation result.
op=r.get('operation',r)
assert op.get('status') in ('failed','succeeded','cancelled'), 'Previous update is not resolved; stop'
PY
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris device-status --inventory --json --device-id "$TASK_DEVICE" > "$TASK_RUN/before.json"
"$TASK_PYTHON" - "$TASK_RUN/before.json" "$TASK_BACKUP/before.json" "$TASK_DEVICE" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]));d=r.get('device',{});old=json.load(open(sys.argv[2]))['device']
assert r.get('ok') and d.get('device_id')==sys.argv[3], 'Identity mismatch'
assert d.get('product_contract')=='esp-mosaico/v2' and d.get('recovery_abi')==2
assert d.get('firmware_mode') in ('normal','recovery')
assert not d.get('queue',{}).get('running'), 'An update is active; do not start another'
if d.get('firmware_mode')=='recovery':
 assert d.get('layout_id')==old.get('layout_id'), 'Unexpected retained layout; stop'
 print('已确认同一开发板处于 Vibe Mode，保留崩溃记录后恢复投屏。')
elif d.get('project_name')=='iphone_screen':
 assert d.get('firmware_sha256')==old.get('firmware_sha256'), 'Unexpected app version; stop'
 print('投屏固件已经恢复。')
else:
 assert d.get('project_name')=='mosaico_shell', 'Unexpected firmware; stop'
PY
# Avoid rewriting an already restored board.
if "$TASK_PYTHON" - "$TASK_RUN/before.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))['device']
sys.exit(0 if d.get('firmware_mode')=='normal' and d.get('project_name')=='iphone_screen' else 1)
PY
then
 log '投屏固件已经恢复，无需重复写入。'
 exit 0
fi
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris logs --snapshot --json --device-id "$TASK_DEVICE" > "$TASK_RUN/before-logs.json"
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris crash --archive --json --device-id "$TASK_DEVICE" > "$TASK_RUN/before-crash.json"
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris system-update --bundle "$TASK_BACKUP/restore.irisfw" --device-id "$TASK_DEVICE" --json > "$TASK_RUN/update.json"
"$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris device-status --inventory --json --device-id "$TASK_DEVICE" > "$TASK_RUN/after.json"
"$TASK_PYTHON" - "$TASK_RUN/after.json" "$TASK_BACKUP/before.json" "$TASK_DEVICE" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]));d=r.get('device',{});old=json.load(open(sys.argv[2]))['device']
assert r.get('ok') and d.get('device_id')==sys.argv[3]
assert d.get('project_name')=='iphone_screen' and d.get('firmware_mode')=='normal'
assert d.get('firmware_sha256')==old.get('firmware_sha256'), 'Firmware hash mismatch'
print('已恢复原投屏固件，设备身份与固件摘要一致。请重新连接 Mosaico-Screen。')
PY
