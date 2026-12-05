"""Pack the six verified board apps for seeding on first container startup."""

import argparse
import json
from pathlib import Path
import struct
import sys
from zipfile import ZipFile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "development/app-container/tools"))
from prepare_device_package import encode_metadata


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apps", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    expected = {"hourglass", "light_camera", "mirror", "motion_camera", "online_radio", "voice_recorder"}
    records = {}
    with ZipFile(args.apps) as archive:
        names = archive.namelist()
        if len(names) != len(expected) * 2 or len(set(names)) != len(names):
            raise ValueError("Expected one manifest and ELF for each of the six apps")
        for name in sorted(names):
            if not name.endswith("/manifest.json"):
                continue
            manifest = json.loads(archive.read(name))
            app_id = manifest["app_id"]
            if app_id not in expected or app_id in records:
                raise ValueError(f"Unexpected or duplicate app: {app_id}")
            if name != f"apps/{app_id}/{manifest['version']}/manifest.json":
                raise ValueError(f"Package path disagrees with manifest: {name}")
            elf = archive.read(name.removesuffix("manifest.json") + "app.elf")
            packed = zlib.compress(elf, level=9)
            records[app_id] = encode_metadata(manifest, elf) + struct.pack("<I", len(packed)) + packed
    if records.keys() != expected:
        raise ValueError("Missing one or more bundled board apps")
    args.output.write_bytes(b"".join(records.values()))


if __name__ == "__main__":
    main()
