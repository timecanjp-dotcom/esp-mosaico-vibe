#!/bin/bash
# Experimental BLE shutter: build and validate feature config before any update.
set -euo pipefail
trap 'TASK_EXIT=$?; if [ "$TASK_EXIT" -ne 0 ]; then echo "蓝牙试验版更新中止，退出码 $TASK_EXIT；请保留日志，不要手动擦除或强制刷写。"; fi' EXIT
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
bash "$TASK_ROOT/development/iphone-screen/tools/build_macos.sh"
"$TASK_ROOT/.tools/host-python/bin/python" - "$TASK_ROOT/projects/iphone_screen/build/sdkconfig" <<'PY'
from pathlib import Path
import sys
config = Path(sys.argv[1]).read_text().splitlines()
for required in ['CONFIG_BT_ENABLED=y', 'CONFIG_BT_NIMBLE_ENABLED=y',
                 'CONFIG_BT_NIMBLE_HID_SERVICE=y', 'CONFIG_BT_NIMBLE_NVS_PERSIST=y',
                 'CONFIG_ESP_COEX_SW_COEXIST_ENABLE=y']:
    if required not in config:
        raise SystemExit('Refusing update; missing feature setting: ' + required)
print('BLE shutter build configuration verified.')
PY
bash "$TASK_ROOT/development/iphone-screen/tools/install_receiver_macos.sh"
echo 'On iPhone: Settings > Bluetooth > Mosaico-Shutter > Pair.'
echo 'Keep Mosaico-Screen Wi-Fi connected. Open Camera in Photo mode.'
echo 'AI single click: zoom. AI double click: one Volume+ shutter key.'
echo 'Test photo capture, Wi-Fi video refresh and Bluetooth reconnect.'
