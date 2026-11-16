"""Production HTTP transport with deterministic SDK/task fakes; no network/device."""
from pathlib import Path
import os, subprocess, tempfile
HERE=Path(__file__).resolve().parents[1]
SOURCE=HERE.parents[1]/'projects/mosaico_shell/components/app_connectivity/connection_http.c'
with tempfile.TemporaryDirectory() as directory:
    root=Path(directory)
    for name in ('esp_http_client.h','esp_crt_bundle.h','esp_heap_caps.h','esp_timer.h','freertos/task.h','freertos/semphr.h'):
        p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('#include "connection_internal.h"\n')
    binary=root/'connection-http'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I',str(root),'-I',str(HERE/'tests/connectivity_http_stubs'),'-I',str(HERE/'sdk'),
        str(SOURCE),str(HERE/'tests/test_connection_http.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))
