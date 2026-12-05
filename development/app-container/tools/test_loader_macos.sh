#!/bin/bash
# Hardware probe followed by restoration of the exact saved working bundle.
# Never rerun after an uncertain update: inspect saved operation records first.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
"$TASK_PYTHON" - <<'PY'
from pathlib import Path
if 'app_loader_probe()' not in Path('projects/mosaico_shell/main/main.c').read_text():
 raise SystemExit('独立 ELF 硬件证明已完成，工程现已切换到桌面开发。此旧验证脚本已停用，未连接或刷写设备。')
PY
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
TASK_DEVICE=4553502d4952495301001c2904d08c56
TASK_RUN="$TASK_ROOT/.codex-runs/app-container/probe-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$TASK_RUN"
log() { printf '%s\n' "$*" | tee -a "$TASK_RUN/run.log"; }
log "验证记录：$TASK_RUN"
TASK_STAGE=preflight
on_exit() {
    TASK_EXIT=$?
    if [ "$TASK_EXIT" -ne 0 ]; then
        if [ "$TASK_STAGE" = preflight ]; then
            log "连接或前置检查未通过，尚未执行刷机。请查看终端错误，并保留 ${TASK_RUN}。"
        else
            log "验证流程中止，请保留 $TASK_RUN 并检查 operation 状态，不要重新刷写或擦除。"
        fi
    fi
}
trap on_exit EXIT
# Fixed layout must match; no resources, credentials or retained prefix changes.
cmp projects/iphone_screen/partitions.csv projects/mosaico_shell/partitions.csv
cp projects/iphone_screen/build/iphone_screen-system-update.irisfw "$TASK_RUN/restore.irisfw"
"$TASK_PYTHON" mosaico.py iris status --all --json > "$TASK_RUN/ownership.json"
"$TASK_PYTHON" mosaico.py iris list --details --json --project projects/mosaico_shell > "$TASK_RUN/discovery.json"
"$TASK_PYTHON" - "$TASK_RUN/discovery.json" "$TASK_DEVICE" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]))
devices=[d for d in r.get('devices',[]) if d.get('device_id')==sys.argv[2]]
if not any(d.get('present') for d in devices):
 print('未发现目标开发板的 USB 连接。请重新插接数据线，确认开发板通电；离线缓存不能作为连接成功的证据。',file=sys.stderr)
 sys.exit(1)
PY
"$TASK_PYTHON" mosaico.py iris device-status --inventory --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/before.json"
"$TASK_PYTHON" - "$TASK_RUN/before.json" "$TASK_DEVICE" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]));d=r.get('device',{})
assert r.get('ok') and d.get('device_id')==sys.argv[2], 'Identity not confirmed'
assert d.get('project_name')=='iphone_screen' and d.get('firmware_mode')=='normal', 'Working app not running'
assert d.get('product_contract')=='esp-mosaico/v2' and d.get('recovery_abi')==2
assert not d.get('queue',{}).get('running'), 'An operation is active'
PY
"$TASK_PYTHON" mosaico.py iris logs --snapshot --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/before-logs.json"
"$TASK_PYTHON" mosaico.py iris crash --archive --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/before-crash.json"
log '临时运行独立 ELF 加载原型；完成后恢复原投屏固件。'
TASK_STAGE=updating
"$TASK_PYTHON" mosaico.py iris system-update --project projects/mosaico_shell --device-id "$TASK_DEVICE" --json > "$TASK_RUN/probe-update.json" 2> "$TASK_RUN/probe-update-error.log"
"$TASK_PYTHON" mosaico.py iris device-status --inventory --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/probe-status.json"
"$TASK_PYTHON" mosaico.py iris logs --snapshot --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/probe-logs.json"
# A completed healthy update permits restoration; unknown writes stop above.
"$TASK_PYTHON" - "$TASK_RUN/probe-status.json" "$TASK_DEVICE" <<'PY'
import json,sys
r=json.load(open(sys.argv[1]));d=r.get('device',{})
assert r.get('ok') and d.get('device_id')==sys.argv[2]
assert d.get('project_name')=='mosaico_shell' and d.get('firmware_mode')=='normal'
assert not d.get('queue',{}).get('running')
PY
(cd projects/mosaico_shell; "$TASK_PYTHON" "$TASK_ROOT/mosaico.py" iris system-update --bundle "$TASK_RUN/restore.irisfw" --device-id "$TASK_DEVICE" --json) > "$TASK_RUN/restore-update.json"
"$TASK_PYTHON" mosaico.py iris device-status --inventory --json --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/restored.json"
"$TASK_PYTHON" - "$TASK_RUN" "$TASK_DEVICE" <<'PY'
import json,sys
from pathlib import Path
p=Path(sys.argv[1]);before=json.loads((p/'before.json').read_text())['device'];after=json.loads((p/'restored.json').read_text())['device']
assert after['device_id']==sys.argv[2] and after['project_name']=='iphone_screen' and after['firmware_mode']=='normal'
assert before['firmware_sha256']==after['firmware_sha256'], 'Restored firmware differs; retain evidence'
assert before.get('boot_id_text',str(before.get('boot_id')))!=after.get('boot_id_text',str(after.get('boot_id')))
print('原投屏固件已恢复，身份与固件摘要一致。')
lines=[]
for line in (p/'probe-logs.json').read_text().splitlines():
 try:row=json.loads(line)
 except ValueError:continue
 text=row.get('text','')
 if 'app_loader:' in text or 'ELF loader prototype result' in text:lines.append(text.strip())
# Snapshots include retained history. Judge and display only the latest run.
results=[i for i,line in enumerate(lines) if 'ELF loader prototype result' in line]
if results:
 lines=lines[(results[-2]+1 if len(results)>1 else 0):results[-1]+1]
print('\n'.join(lines[-12:]))
expected=['probe_a v1: PASS','probe_b v1: PASS','probe_a v2: PASS']
text='\n'.join(lines)
passed=all(value in text for value in expected) and text.count('probe_b v1: PASS') >= 2 and 'ELF loader prototype result: ESP_OK' in text
(p/'proof-result.json').write_text(json.dumps({'loader_passed':passed,'mirror_restored':True},indent=2))
print('加载验证通过。' if passed else '原投屏已恢复，但加载验证未通过；请保留日志。')
print('请将完成消息发给我，正式首页和投屏迁移仍需继续开发。')
PY
"$TASK_PYTHON" mosaico.py iris release --project projects/mosaico_shell --device-id "$TASK_DEVICE" > "$TASK_RUN/release.txt"
