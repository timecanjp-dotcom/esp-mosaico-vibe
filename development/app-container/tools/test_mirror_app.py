"""Run the actual independently linked App logic against explicit host services."""
from pathlib import Path
import subprocess
import tempfile
HERE = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    source = root/'mirror.c'
    source.write_text('#define app_main mirror_entry\n'+(HERE/'apps/mirror/main.c').read_text())
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I',str(HERE/'sdk'),str(source),str(HERE/'tests/test_mirror_app.c'),
        '-o',str(root/'test')],check=True)
    subprocess.run([str(root/'test')],check=True)
    private = HERE.parents[1]/'projects/mosaico_shell/components/app_platform/private'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I',str(private),str(HERE/'tests/test_platform_pixels.c'),
        '-o',str(root/'pixels')],check=True)
    subprocess.run([str(root/'pixels')],check=True)
