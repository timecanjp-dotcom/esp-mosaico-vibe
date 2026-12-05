"""Pack the GSP scene and compile the independently installable RISC-V ELF."""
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
COMPONENT = APP / "components/app_motion_camera"
PIN = "7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe"


def generate_ui(generated, *, pack=True):
    gspc = Path(os.environ.get("GSPC_EXECUTABLE", ROOT / ".tools/gsp/gspc-0.6.1/gspc"))
    command = [
        str(gspc), "pack", str(COMPONENT / "ui/main.json"),
        "--pixel-format", "rgb565", "--platform-soc", "esp32s31", "--psram",
        "--disable-jpeg", "--deployable", "--gen-dir", str(generated),
        "--api-header", str(generated / "bundle_gsp.h"), "-o", str(generated / "app.gspb"),
    ]
    subprocess.run(command, check=True)
    scene, = json.loads((generated / "bundle_gsp.api.json").read_text())["scenes"]
    aliases = ["#pragma once"]
    for items, prefix, key in [
        (scene["binds"], "BIND", "bind_id"), (scene["callbacks"], "ACT_ID", "action_id"),
    ]:
        aliases.extend(f"#define GSP_MOTION_{prefix}_{it['name'].upper()} {it[key]}u" for it in items)
    (generated / "motion_camera_ui_ids.h").write_text("\n".join(aliases) + "\n")
    if not pack:
        return
    bundle = generated / "app.gspb"
    assembly = generated / "ui.S"
    assembly.write_text(
        '.section .rodata\n.balign 64\n.global motion_camera_ui_bundle\n'
        f'motion_camera_ui_bundle:\n.incbin "{bundle}"\n.balign 4\n'
        '.global motion_camera_ui_bundle_size\nmotion_camera_ui_bundle_size:\n'
        f'.word {bundle.stat().st_size}\n'
    )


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
    if (output / "manifest.json").exists():
        raise SystemExit("Published app version exists")

    with tempfile.TemporaryDirectory(prefix="mosaico-motion-ui-") as directory:
        generated = Path(directory)
        generate_ui(generated)
        elf = generated / "app.elf"
        subprocess.run([
            str(compiler), "-mno-cm-popret", "-mabi=ilp32f",
            "-march=rv32imafcb_zicsr_zifencei_zcb_zcmp_zcmt_xesploop_xespv", "-mtune=esp32s31",
            "-std=c11", "-Os", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
            "-nostdlib", "-nostartfiles", "-fno-builtin", "-fno-tree-loop-distribute-patterns",
            "-Wl,-e,app_main", "-Wl,--hash-style=sysv", "-Wl,--no-undefined",
            *(f"-I{path}" for path in (SDK, COMPONENT / "include", generated)),
            f"-DAPP_VERSION={version}", str(APP / "main/container_main.c"),
            str(COMPONENT / "app_motion_camera.c"), str(generated / "ui.S"), "-o", str(elf),
        ], check=True)
        raw = elf.read_bytes()
    if raw[:6] != b"\x7fELF\x01\x01" or raw[18:20] != b"\xf3\x00":
        raise SystemExit("Unexpected ELF target")
    output.mkdir(parents=True, exist_ok=True)
    (output / "app.elf").write_bytes(raw)
    manifest = output / "manifest.json"
    manifest.write_text(json.dumps({
        "schema": 1, "app_id": "motion_camera", "version": version, "abi": 2, "target": "esp32s31",
        "executable": "app.elf", "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
    }, indent=2) + "\n")
    print(manifest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path)
    mode.add_argument("--ui-ids", type=Path)
    parser.add_argument("--version", type=int, default=1)
    args = parser.parse_args()
    if not 1 <= args.version <= 4294967295:
        parser.error("Version must be an unsigned 32-bit positive integer")
    if args.ui_ids:
        args.ui_ids.mkdir(parents=True, exist_ok=True)
        generate_ui(args.ui_ids, pack=False)
    else:
        build(args.output, args.version)
