"""Run real controller/host ownership tests with explicit hardware fakes."""
from pathlib import Path
import subprocess
import tempfile
APP=Path(__file__).resolve().parents[1]
ROOT=APP.parents[1]
with tempfile.TemporaryDirectory(prefix='light-camera-tests-') as directory:
    common=['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',
        '-I'+str(ROOT/'development/app-container/sdk'),'-I'+str(APP/'components/app_camera/include'),
        '-I'+str(APP/'tests'),'-I'+str(ROOT/'projects/mosaico_shell/components/app_platform/private')]
    cases={
        'camera':(['tests/test_camera.c','components/app_camera/app_camera.c',
                   'components/app_camera/camera_filter.c','main/container_main.c'],[]),
        'host':(['tests/test_camera_host.c'],['-DMOSAICO_CAMERA_HOST_TEST',
                str(ROOT/'projects/mosaico_shell/components/app_platform/platform_camera.c')])}
    for name,(sources,flags) in cases.items():
        binary=Path(directory)/name
        subprocess.run(common+flags+[str(APP/source) for source in sources]+['-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)

    share=ROOT/'projects/mosaico_shell/components/app_photo_share'
    binary=Path(directory)/'share'
    subprocess.run(common+['-I'+str(share/'include'),'-I'+str(share/'third_party'),
        str(APP/'tests/test_photo_share.c'),str(share/'photo_share.c'),str(share/'photo_qr.c'),
        str(share/'third_party/qrcodegen.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary),str(Path(directory)/'photos')],check=True)

    binary=Path(directory)/'share-host'
    subprocess.run(common+['-DMOSAICO_SHARE_HOST_TEST','-I'+str(share/'include'),'-I'+str(share/'third_party'),
        str(APP/'tests/test_photo_share_host.c'),
        str(ROOT/'projects/mosaico_shell/components/app_platform/platform_photo_share.c'),
        str(share/'photo_share.c'),str(share/'photo_qr.c'),str(share/'third_party/qrcodegen.c'),
        '-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
