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
COMPONENT = APP / "components/app_spirit_level"
PIN = "7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe"
BUBBLE_RADIUS_STEPS = 8
BUBBLE_STEP = 10
HORIZON_LIMIT = 20


def expand_scene(output):
    scene_file = COMPONENT / "ui/main.json"
    scene = json.loads(scene_file.read_text())
    scene["font"] = str((scene_file.parent / scene["font"]).resolve())
    for obj in scene["objects"]:
        if "image" in obj:
            obj["image"] = str((scene_file.parent / obj["image"]).resolve())
    bubble = next(obj for obj in scene["objects"] if obj.get("bind") == "bubble")
    index = scene["objects"].index(bubble)
    bubbles = []
    for row in range(BUBBLE_RADIUS_STEPS * 2 + 1):
        for col in range(BUBBLE_RADIUS_STEPS * 2 + 1):
            dx, dy = col - BUBBLE_RADIUS_STEPS, row - BUBBLE_RADIUS_STEPS
            if dx * dx + dy * dy <= 73:
                bubbles.append(dict(bubble, x=bubble["x"] + dx * BUBBLE_STEP,
                    y=bubble["y"] + dy * BUBBLE_STEP, bind=f"bubble_{row}_{col}"))
    scene["objects"][index] = bubbles[0]
    scene["objects"].extend(bubbles[1:])
    horizon = next(obj for obj in scene["objects"] if obj.get("bind") == "horizon")
    frames = [
        dict(horizon, rotation=degrees, bind=f"horizon_angle_{index}")
        for index, degrees in enumerate(range(-HORIZON_LIMIT, HORIZON_LIMIT + 1))
    ]
    scene["objects"][scene["objects"].index(horizon)] = frames[0]
    scene["objects"].extend(frames[1:])
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(scene, ensure_ascii=False) + "\n")


def generate_ui(generated, *, pack=True):
    gspc = Path(os.environ.get("GSPC_EXECUTABLE", ROOT / ".tools/gsp/gspc-0.6.1/gspc"))
    scene_path = generated / "level_scene.json"
    expand_scene(scene_path)
    command = [
        str(gspc), "pack", str(scene_path),
        "--pixel-format", "rgb565", "--platform-soc", "esp32s31", "--psram",
        "--disable-jpeg", "--deployable", "--gen-dir", str(generated),
        "--api-header", str(generated / "bundle_gsp.h"), "-o", str(generated / "app.gspb"),
    ]
    subprocess.run(command, check=True)
    scene, = json.loads((generated / "bundle_gsp.api.json").read_text())["scenes"]
    aliases = ["#pragma once"]
    binds = {item["name"]: item["bind_id"] for item in scene["binds"]}
    aliases.extend(f"#define GSP_LEVEL_BIND_{name.upper()} {bind}u"
                   for name, bind in binds.items() if not name.startswith(("bubble_", "horizon_angle_")))
    aliases.extend(f"#define GSP_LEVEL_ACT_ID_{item['name'].upper()} {item['action_id']}u"
                   for item in scene["callbacks"])
    width = BUBBLE_RADIUS_STEPS * 2 + 1
    rows = ["{" + ", ".join(str(binds.get(f"bubble_{row}_{col}", 65535))
                           for col in range(width)) + "}" for row in range(width)]
    aliases.extend([f"#define GSP_LEVEL_BUBBLE_RADIUS_STEPS {BUBBLE_RADIUS_STEPS}",
                    f"#define GSP_LEVEL_BUBBLE_STEP {BUBBLE_STEP}",
                    "#define GSP_LEVEL_BUBBLE_BINDS {" + ", ".join(rows) + "}"])
    horizon_ids = ", ".join(str(binds[f"horizon_angle_{index}"])
                            for index in range(HORIZON_LIMIT * 2 + 1))
    aliases.extend([f"#define GSP_LEVEL_HORIZON_LIMIT {HORIZON_LIMIT}",
                    "#define GSP_LEVEL_HORIZON_BINDS {" + horizon_ids + "}"])
    (generated / "spirit_level_ui_ids.h").write_text("\n".join(aliases) + "\n")
    if not pack:
        return
    bundle = generated / "app.gspb"
    assembly = generated / "ui.S"
    assembly.write_text(
        '.section .rodata\n.balign 64\n.global spirit_level_ui_bundle\n'
        f'spirit_level_ui_bundle:\n.incbin "{bundle}"\n.balign 4\n'
        '.global spirit_level_ui_bundle_size\nspirit_level_ui_bundle_size:\n'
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

    (APP / "build-ui").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="mosaico-level-ui-", dir=APP / "build-ui") as directory:
        generated = Path(directory)
        generate_ui(generated)
        elf = generated / "app.elf"
        subprocess.run([
            str(compiler), "-mno-cm-popret", "-mabi=ilp32f",
            "-march=rv32imafcb_zicsr_zifencei_zcb_zcmp_zcmt_xesploop_xespv", "-mtune=esp32s31",
            "-std=c11", "-Os", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-fno-math-errno",
            "-nostdlib", "-nostartfiles", "-fno-builtin", "-fno-tree-loop-distribute-patterns",
            "-Wl,-e,app_main", "-Wl,--hash-style=sysv", "-Wl,--no-undefined",
            *(f"-I{path}" for path in (SDK, COMPONENT / "include", generated)),
            f"-DAPP_VERSION={version}", str(APP / "main/container_main.c"),
            str(COMPONENT / "app_spirit_level.c"), str(generated / "ui.S"), "-o", str(elf),
        ], check=True, env={**os.environ, "TMPDIR": str(generated)})
        raw = elf.read_bytes()
    if raw[:6] != b"\x7fELF\x01\x01" or raw[18:20] != b"\xf3\x00":
        raise SystemExit("Unexpected ELF target")
    output.mkdir(parents=True, exist_ok=True)
    (output / "app.elf").write_bytes(raw)
    manifest = output / "manifest.json"
    manifest.write_text(json.dumps({
        "schema": 1, "app_id": "spirit_level", "version": version, "abi": 2, "target": "esp32s31",
        "executable": "app.elf", "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
    }, indent=2) + "\n")
    print(manifest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path)
    mode.add_argument("--ui-ids", type=Path)
    mode.add_argument("--scene", type=Path, help="Expand the same scene for the native simulator")
    parser.add_argument("--version", type=int, default=6)
    args = parser.parse_args()
    if not 1 <= args.version <= 4294967295:
        parser.error("Version must be an unsigned 32-bit positive integer")
    if args.scene:
        expand_scene(args.scene)
    elif args.ui_ids:
        args.ui_ids.mkdir(parents=True, exist_ok=True)
        generate_ui(args.ui_ids, pack=False)
    else:
        build(args.output, args.version)
