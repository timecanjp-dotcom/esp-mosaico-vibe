"""Ownership tests for production image adapter with explicit JPEG/GSP fakes."""
from pathlib import Path
import subprocess
import tempfile
HERE=Path(__file__).resolve().parents[1]
PLATFORM=HERE.parents[1]/'projects/mosaico_shell/components/app_platform'
with tempfile.TemporaryDirectory() as directory:
    root=Path(directory)
    (root/'esp_timer.h').write_text('#include <stdint.h>\nint64_t esp_timer_get_time(void);\n')
    source=root/'image.c'
    source.write_text((PLATFORM/'platform_image.c').read_text().replace(
        '#include "platform_internal.h"','#include "platform_image_test_types.h"'))
    binary=root/'image-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I',str(root),'-I',str(HERE/'tests'),'-I',str(HERE/'sdk'),'-I',str(PLATFORM/'private'),
        str(source),str(HERE/'tests/test_platform_image.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
