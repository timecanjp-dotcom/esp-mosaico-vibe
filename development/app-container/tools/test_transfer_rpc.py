"""Compile production mailbox against minimal native Iris/FreeRTOS declarations."""
from pathlib import Path
import os
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
TRANSFER = HERE.parents[1] / 'projects/mosaico_shell/components/app_transfer'
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    (root / 'freertos').mkdir()
    (root / 'esp_err.h').write_text('''#pragma once
typedef int esp_err_t;
enum { ESP_OK=0, ESP_ERR_INVALID_SIZE=1, ESP_ERR_INVALID_ARG=2,
       ESP_ERR_INVALID_STATE=3, ESP_ERR_NO_MEM=4 };
''')
    (root / 'esp_iris.h').write_text('''#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
typedef struct {uint16_t service_id,method_id;uint32_t request_id,deadline_ms;
 const uint8_t *payload;size_t payload_size;} esp_iris_rpc_request_t;
typedef esp_err_t (*esp_iris_rpc_handler_t)(const esp_iris_rpc_request_t *,uint8_t *,size_t,size_t *,void *);
esp_err_t esp_iris_rpc_register(uint16_t,uint16_t,esp_iris_rpc_handler_t,void *);
esp_err_t esp_iris_rpc_unregister(uint16_t,uint16_t);
''')
    (root / 'esp_random.h').write_text('#include <stdint.h>\nuint32_t esp_random(void);\n')
    (root / 'freertos/FreeRTOS.h').write_text('''#pragma once
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
''')
    binary = root / 'rpc-test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-I', str(root),
                    '-I', str(TRANSFER/'include'), str(TRANSFER/'app_transfer_rpc.c'),
                    str(HERE/'tests/test_transfer_rpc.c'), '-o', str(binary)], check=True)
    # The production component intentionally lives until reboot; the isolated
    # harness keeps that allocation alive at process exit, matching this contract.
    subprocess.run([str(binary)], check=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
