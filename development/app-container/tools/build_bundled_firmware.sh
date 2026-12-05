#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 ]]; then
    echo "Usage: bash build_bundled_firmware.sh <new-output-directory>" >&2
    exit 2
fi
mkdir "$1"
output=$(cd "$1" && pwd)
cd "$(dirname "$0")/../../.."

export GSPC_EXECUTABLE
GSPC_EXECUTABLE=$(python3 submodule/esp-mosaico-utils/shared/gsp/fetch.py \
    --toolchain submodule/esp-mosaico-utils/mosaico-tools/gsp-toolchain.json)

for package in hourglass:7 light_camera:25 motion_camera:1 online_radio:9 voice_recorder:11; do
    app=${package%:*}
    version=${package#*:}
    app_output="$output/apps/$app"
    case "$app" in
        hourglass|motion_camera|voice_recorder) app_output="$app_output/$version" ;;
    esac
    python3 "projects/$app/tools/build_app.py" --version "$version" --output "$app_output"
done

idf.py -C projects/mosaico_shell reconfigure
python3 development/app-container/tools/build_probes.py
mkdir -p "$output/apps/mirror/1"
cp development/app-container/out/mirror/1/{manifest.json,app.elf} "$output/apps/mirror/1/"
python3 - "$output" <<'PY'
from pathlib import Path
from sys import argv
from zipfile import ZIP_DEFLATED, ZipFile

root = Path(argv[1])
manifests = sorted(root.glob("apps/*/*/manifest.json"))
if len(manifests) != 6:
    raise SystemExit("Expected six application manifests")
with ZipFile(root / "TileRelay-Board-Apps.zip", "w", ZIP_DEFLATED) as archive:
    for manifest in manifests:
        for entry in (manifest, manifest.with_name("app.elf")):
            archive.write(entry, entry.relative_to(root))
PY

idf.py -C projects/mosaico_shell -B "$output/firmware" \
    -D "MOSAICO_BUNDLED_APPS=$output/TileRelay-Board-Apps.zip" build
