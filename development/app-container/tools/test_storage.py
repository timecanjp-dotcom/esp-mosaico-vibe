"""Compile the production mount guard; using real LittleFS with simulated NOR and VFS registration."""
from pathlib import Path
import subprocess,tempfile
HERE=Path(__file__).resolve().parents[1];ROOT=HERE.parents[1]
STORE=ROOT/'projects/mosaico_shell/components/app_storage'
LFS=ROOT/'projects/mosaico_shell/managed_components/joltwallet__littlefs/src/littlefs'
with tempfile.TemporaryDirectory() as directory:
    binary=Path(directory)/'storage-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-DCONFIG_LITTLEFS_READ_SIZE=128','-DCONFIG_LITTLEFS_WRITE_SIZE=128',
        '-DCONFIG_LITTLEFS_CACHE_SIZE=512','-DCONFIG_LITTLEFS_LOOKAHEAD_SIZE=128',
        '-DCONFIG_LITTLEFS_BLOCK_CYCLES=512','-I',str(LFS),
        '-I',str(HERE/'tests/storage_stubs'),'-I',str(STORE/'include'),str(STORE/'app_storage.c'),
        str(HERE/'tests/test_storage.c'),str(LFS/'lfs.c'),str(LFS/'lfs_util.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
