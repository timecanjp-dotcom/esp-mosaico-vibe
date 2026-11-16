"""Run the production portable lifecycle on the host; never touches USB."""
from pathlib import Path
import subprocess, tempfile
HERE=Path(__file__).resolve().parents[1]
ROOT=HERE.parents[1]
RUNTIME=ROOT/'projects/mosaico_shell/components/app_runtime'
with tempfile.TemporaryDirectory() as directory:
    binary=Path(directory)/'runtime-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                    '-fsanitize=address,undefined','-I',str(RUNTIME/'include'),
                    '-I',str(HERE/'sdk'),str(RUNTIME/'app_runtime.c'),
                    str(HERE/'tests/test_runtime.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
    navigation=ROOT/'projects/mosaico_shell/components/app_navigation'
    binary=Path(directory)/'navigation-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                    '-fsanitize=address,undefined','-I',str(navigation/'include'),
                    str(navigation/'app_navigation.c'),str(HERE/'tests/test_navigation.c'),
                    '-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
    loader=ROOT/'projects/mosaico_shell/components/app_loader'
    binary=Path(directory)/'file-loader-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                    '-fsanitize=address,undefined','-I',str(HERE/'tests/loader_stubs'),
                    '-I',str(RUNTIME/'include'),'-I',str(loader/'include'),
                    '-I',str(HERE/'sdk'),str(RUNTIME/'app_runtime.c'),
                    str(loader/'app_loader_file.c'),str(HERE/'tests/test_loader_file.c'),
                    '-o',str(binary)],check=True)
    sample=Path(directory)/'sample.elf'
    sample.write_bytes(b'\x7fELF'+bytes(60))
    subprocess.run([str(binary),str(sample)],check=True)
    binary=Path(directory)/'lifecycle-app-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                    '-fsanitize=address,undefined','-I',str(HERE/'sdk'),
                    str(HERE/'apps/lifecycle_probe/main.c'),
                    str(HERE/'tests/test_lifecycle_app.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
