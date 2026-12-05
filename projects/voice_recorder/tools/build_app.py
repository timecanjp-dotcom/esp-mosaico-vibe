"""Build the independent recorder ELF and its matching GSP scene."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

APP = Path(__file__).resolve().parents[1]
ROOT = APP.parents[1]
SDK = ROOT / "development/app-container/sdk"
RECORDER = SDK.parent / "recorder"
COMPONENT = APP / "components/app_recorder"
PIN = "7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe"


def build(output, version):
    idf = Path(os.environ.get("IDF_PATH", ROOT / ".tools/esp-idf-7b9cc1ac"))
    if subprocess.check_output(["git", "-C", str(idf), "rev-parse", "HEAD"], text=True).strip() != PIN:
        raise SystemExit("Unexpected ESP-IDF revision")
    compiler = shutil.which("riscv32-esp-elf-gcc")
    if not compiler:
        compiler = next((ROOT / ".tools/espressif/tools").glob(
            "riscv32-esp-elf/*/riscv32-esp-elf/bin/riscv32-esp-elf-gcc"
        ), None)
    if not compiler:
        raise SystemExit("Pinned toolchain not found")
    output.mkdir(parents=True, exist_ok=True)
    manifest = output / "manifest.json"
    if manifest.exists():
        raise SystemExit("Published app version exists")
    with tempfile.TemporaryDirectory(prefix="mosaico-recorder-ui-") as generated:
        ui = Path(generated)
        gspc = Path(os.environ.get("GSPC_EXECUTABLE", ROOT / ".tools/gsp/gspc-0.6.1/gspc"))
        bundle = ui / "app.gspb"
        source = COMPONENT / "ui/main.json"
        subprocess.run([
            str(gspc), "pack", str(source), "--pixel-format", "rgb565",
            "--platform-soc", "esp32s31", "--psram", "--disable-jpeg", "--deployable",
            "--gen-dir", str(ui), "--api-header", str(ui / "bundle_gsp.h"), "-o", str(bundle)
        ], check=True)
        scenes = json.loads((ui / "bundle_gsp.api.json").read_text())["scenes"]
        scene, = scenes
        ids = ["#pragma once"]
        for entries, prefix, key in [(scene["binds"], "BIND", "bind_id"), (scene["callbacks"], "ACT_ID", "action_id")]:
            ids.extend(f"#define GSP_RECORDER_{prefix}_{item['name'].upper()} {item[key]}u" for item in entries)
        (ui / "recorder_ui_ids.h").write_text("\n".join(ids) + "\n")
        data = bundle.read_bytes()
        if not 64 <= len(data) <= 2 * 1024 * 1024:
            raise SystemExit("Recorder scene outside the platform size limits")
        chunks = [",".join(f"0x{byte:02x}" for byte in data[i:i + 24]) for i in range(0, len(data), 24)]
        embedded = ui / "recorder_ui_bundle.c"
        embedded.write_text("#include <stddef.h>\n"
                            "const unsigned char recorder_ui_bundle[] __attribute__((aligned(64))) = {\n"
                            + ",\n".join(chunks)
                            + "\n};\nconst size_t recorder_ui_bundle_size = sizeof(recorder_ui_bundle);\n")
        elf = output / "app.elf"
        subprocess.run([
            str(compiler), "-mno-cm-popret", "-mabi=ilp32f",
            "-march=rv32imafcb_zicsr_zifencei_zcb_zcmp_zcmt_xesploop_xespv", "-mtune=esp32s31",
            "-std=c11", "-Os", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
            "-nostdlib", "-nostartfiles", "-fno-builtin", "-fno-tree-loop-distribute-patterns",
            "-Wl,-e,app_main", "-Wl,--hash-style=sysv", "-Wl,--no-undefined",
            *(f"-I{path}" for path in [SDK, RECORDER, COMPONENT, ui]), f"-DAPP_VERSION={version}",
            str(APP / "main/container_main.c"), str(COMPONENT / "app_recorder.c"),
            str(RECORDER / "recorder_screen.c"),
            str(embedded), "-o", str(elf),
        ], check=True)
    raw = elf.read_bytes()
    if raw[:6] != b"\x7fELF\x01\x01" or raw[18:20] != b"\xf3\x00":
        raise SystemExit("Unexpected ELF target")
    manifest.write_text(json.dumps({
        "schema": 1, "app_id": "voice_recorder", "version": version, "abi": 2, "target": "esp32s31",
        "executable": "app.elf", "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
    }, indent=2) + "\n")
    print(manifest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--version", type=int, default=1)
    args = parser.parse_args()
    if not 1 <= args.version <= 4294967295:
        parser.error("Version must be an unsigned 32-bit positive integer")
    build(args.output, args.version)
