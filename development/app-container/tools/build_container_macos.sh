#!/bin/bash
# BUILD ONLY. Device delivery is a separate explicit workflow.
set -euo pipefail
TASK_ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$TASK_ROOT"
export IDF_PATH="$TASK_ROOT/.tools/esp-idf-7b9cc1ac"
export IDF_TOOLS_PATH="$TASK_ROOT/.tools/espressif"
export PATH="$TASK_ROOT/.tools/host-python/bin:$PATH"
TASK_PYTHON="$TASK_ROOT/.tools/host-python/bin/python"
export SSL_CERT_FILE="$("$TASK_PYTHON" -c 'import certifi; print(certifi.where())')"
export REQUESTS_CA_BUNDLE="$SSL_CERT_FILE"
if [ -x "$TASK_ROOT/.tools/gsp/gspc-0.6.1/gspc" ]; then
    export GSPC_EXECUTABLE="$TASK_ROOT/.tools/gsp/gspc-0.6.1/gspc"
fi
TASK_RUNNER="$TASK_ROOT/submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
[ "$(git -C "$IDF_PATH" rev-parse HEAD)" = '7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe' ]
"$TASK_PYTHON" development/app-container/tools/build_probes.py
"$TASK_PYTHON" development/app-container/tools/check_storage_layout.py
"$TASK_PYTHON" development/app-container/tools/test_storage.py
"$TASK_PYTHON" development/app-container/tools/test_store_catalog.py
"$TASK_PYTHON" development/app-container/tools/test_store_transactions.py
"$TASK_PYTHON" development/app-container/tools/test_app_management.py
"$TASK_PYTHON" development/app-container/tools/test_transfer.py
"$TASK_PYTHON" development/app-container/tools/test_transfer_rpc.py
"$TASK_PYTHON" development/app-container/tests/test_install_client.py
"$TASK_PYTHON" development/app-container/tests/test_update_audit.py
"$TASK_PYTHON" development/app-container/tests/test_container_migration.py
"$TASK_PYTHON" development/app-container/tests/test_preservation.py
"$TASK_PYTHON" development/app-container/tests/test_device_workflow.py
"$TASK_PYTHON" development/app-container/tests/test_desktop_workflow.py
"$TASK_PYTHON" development/app-container/tools/test_runtime.py
"$TASK_PYTHON" development/app-container/tools/test_orientation.py
"$TASK_PYTHON" development/app-container/tools/test_mirror_app.py
"$TASK_PYTHON" development/app-container/tools/test_platform_image.py
"$TASK_PYTHON" development/app-container/tools/test_display_budget.py
"$TASK_PYTHON" development/app-container/tests/test_mirror_deployment.py
"$TASK_PYTHON" "$TASK_RUNNER" --project projects/mosaico_shell doctor
# Defaults do not override existing generated settings. Apply only the named
# hardware-service settings for independent Apps, without resetting other config.
"$TASK_PYTHON" - <<'PY'
from pathlib import Path
p=Path('projects/mosaico_shell/build/sdkconfig')
if p.exists():
 lines=p.read_text().splitlines()
 desired={'CONFIG_SPIRAM_PRE_CONFIGURE_MEMORY_PROTECTION':'n'}
 for line in Path('projects/mosaico_shell/sdkconfig.application.defaults').read_text().splitlines():
  if line.startswith(('CONFIG_BT_','CONFIG_HTTPD_','CONFIG_ESP_COEX_')) and '=' in line:
   key,value=line.split('=',1);desired[key]=value
  elif line.startswith('# CONFIG_BT_') and line.endswith(' is not set'):
   desired[line[2:-11]]='n'
 for key,value in desired.items():
  lines=[line for line in lines if not line.startswith(key+'=') and line != '# '+key+' is not set']
  lines.append('# '+key+' is not set' if value=='n' else key+'='+value)
 p.write_text('\n'.join(lines)+'\n')
PY
"$TASK_PYTHON" "$TASK_RUNNER" --project projects/mosaico_shell build
