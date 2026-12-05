"""Pack the GSP scene and compile the independently installable RISC-V ELF."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

APP = Path(__file__).resolve().parents[1]
ROOT = APP.parents[1]
SDK = ROOT / "development/app-container/sdk"
COMPONENT = APP / "components/app_hourglass"
PIN = "7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe"
WIDTH, ROWS = 19, 33
GRAINS = 126
FLIGHTS, DROPS = 16, 12
MATRIX_LEFT, MATRIX_TOP = 15, 101
PITCH_X, PITCH_Y = 7, 9
MATRIX_W, MATRIX_H = 270, 324
DIAMOND_X, DIAMOND_Y = 5, 7
TILE_W, TILE_H = 2*DIAMOND_X+1, 2*DIAMOND_Y+1
BACKGROUND = bytes.fromhex("110e1b")
PROFILE = ((0, 9), (9, 9), (60, 119), (105, 119), (119, 105))
DIGITS = (
    ("111", "101", "101", "101", "111"), ("010", "110", "010", "010", "111"),
    ("111", "001", "111", "100", "111"), ("111", "001", "111", "001", "111"),
    ("101", "101", "111", "001", "001"), ("111", "100", "111", "001", "111"),
    ("111", "100", "111", "101", "111"), ("111", "001", "001", "010", "010"),
    ("111", "101", "111", "101", "111"), ("111", "101", "111", "001", "111"),
)


def write_png(path, width, height, rows, *, alpha=False):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    path.write_bytes(b"\x89PNG\r\n\x1a\n" +
                     chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 6 if alpha else 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(b"".join(b"\0" + row for row in rows))) +
                     chunk(b"IEND", b""))


def digit_png(path, glyph, scale):
    bright = bytes.fromhex("ffe4a0")
    rows = [b"".join((bright if c == "1" else BACKGROUND) * scale for c in row)
            for row in glyph for _ in range(scale)]
    write_png(path, 3 * scale, 5 * scale, rows)


def tile_center(row, col):
    offset = (PITCH_X if row < ROWS//2 else -PITCH_X) if row % 2 and abs(row-ROWS//2) > 1 else 0
    return (MATRIX_W//2 + (col - WIDTH//2)*2*PITCH_X + offset,
            MATRIX_H//2 + (row - ROWS//2)*PITCH_Y)


def diamond_pixels():
    for y in range(-DIAMOND_Y, DIAMOND_Y+1):
        for x in range(-DIAMOND_X, DIAMOND_X+1):
            if abs(x)*DIAMOND_Y + abs(y)*DIAMOND_X <= DIAMOND_X*DIAMOND_Y:
                yield x, y


def frame_reach(y):
    level = abs(y - MATRIX_H//2)*7//PITCH_Y
    for (a, inner), (b, outer) in zip(PROFILE, PROFILE[1:]):
        if a <= level <= b:
            return (inner + (outer-inner)*(level-a)//(b-a))*PITCH_X//7
    return 0


def matrix_png(output, cells):
    rim, chamber = bytes.fromhex("a695af"), bytes.fromhex("140f20")
    rows = []
    for y in range(MATRIX_H):
        reach = frame_reach(y)
        row = bytearray(BACKGROUND * MATRIX_W)
        if reach:
            center = MATRIX_W//2
            for x in range(center-reach, center+reach+1):
                edge = abs(x-center) >= reach-3 or abs(y-MATRIX_H//2)*7//PITCH_Y >= 116
                row[x*3:x*3+3] = rim if edge else chamber
        rows.append(row)
    dark = tuple(bytes.fromhex(color) for color in ("2a2238", "292136", "302640", "251e32"))
    for row, col in cells:
        cx, cy = tile_center(row, col)
        color = dark[(row*5 + col*7) % len(dark)]
        for dx, dy in diamond_pixels():
            x, y = cx+dx, cy+dy
            rows[y][x*3:x*3+3] = color
    write_png(output / "matrix.png", MATRIX_W, MATRIX_H, rows)

    for i, (light, shade) in enumerate((("ffd46c", "f2a441"), ("ffe295", "f4b34d"),
                                         ("ffc957", "ed9637"), ("ffda7d", "f7aa45"))):
        tile = [bytearray(TILE_W*4) for _ in range(TILE_H)]
        for dx, dy in diamond_pixels():
            x = (dx+DIAMOND_X)*4
            edge = abs(dx)*DIAMOND_Y + abs(dy)*DIAMOND_X + DIAMOND_Y > DIAMOND_X*DIAMOND_Y
            color = shade if edge and dy >= 1 else light
            tile[dy+DIAMOND_Y][x:x+4] = bytes.fromhex(color + "ff")
        write_png(output / f"grain-{i}.png", TILE_W, TILE_H, tile, alpha=True)
    pixels = ("00100", "01110", "11111", "11111", "01110", "00100")
    write_png(output / "drop.png", 5, len(pixels), [
        b"".join(bytes.fromhex("ffd46cff") if bit == "1" else bytes(4) for bit in row)
        for row in pixels
    ], alpha=True)


def chamber_rows():
    center = MATRIX_W//2
    for row in range(ROWS):
        cols = []
        for col in range(WIDTH):
            cx, cy = tile_center(row, col)
            if all(abs(cx+dx-center) <= frame_reach(cy+dy)-4 for dx, dy in diamond_pixels()):
                cols.append(col)
        assert cols and cols == list(range(cols[0], cols[-1]+1))
        yield cols


def chamber_cells():
    for row, cols in enumerate(chamber_rows()):
        for col in cols:
            yield row, col


def expand_scene(output):
    scene_file = COMPONENT / "ui/main.json"
    scene = json.loads(scene_file.read_text())
    scene["font"] = str((scene_file.parent / scene["font"]).resolve())
    objects = scene["objects"]
    parents = {item.get("name"): index for index, item in enumerate(objects)}
    glass = parents["glass"]
    left, top, divider = MATRIX_LEFT, MATRIX_TOP, 293

    def box(parent, x, y, w, h, color):
        objects.append(dict(type="container", parent=parent, x=x, y=y, w=w, h=h, bg_color=color))

    output.parent.mkdir(parents=True, exist_ok=True)
    assert left+MATRIX_W < divider and top+MATRIX_H < scene["h"]
    box(glass, divider, 172, 2, 184, "#423653")
    box(parents["clock"], 321, 277, 6, 6, "#FFE4A0")
    free_panel = next(i for i, item in enumerate(objects) if item.get("bind") == "free_panel")
    box(free_panel, 321, 220, 6, 6, "#FFE4A0")
    cells = list(chamber_cells())
    matrix_png(output.parent, cells)
    objects.append(dict(type="image", parent=glass, x=left, y=top, w=MATRIX_W, h=MATRIX_H,
                        image="matrix.png"))
    for row, col in cells:
        cx, cy = tile_center(row, col)
        objects.append(dict(type="image", parent=glass, x=left+cx-DIAMOND_X, y=top+cy-DIAMOND_Y,
                            w=TILE_W, h=TILE_H,
                            image=f"grain-{(row*5 + col*7) % 4}.png",
                            bind=f"sand_{row*WIDTH+col}", bind_target="visible", hidden=True))
    for index in range(FLIGHTS + DROPS):
        name = f"flight_{index}"
        small = index >= FLIGHTS
        w, h = (5, 6) if small else (TILE_W, TILE_H)
        objects.append(dict(type="image", parent=glass, name=name,
                            x={"default": left, "min": left, "max": left+MATRIX_W-TILE_W},
                            y={"default": top, "min": top, "max": top+MATRIX_H-TILE_H},
                            w=w, h=h, image="drop.png" if small else f"grain-{index%4}.png",
                            bind=name, bind_target="visible", hidden=True))
    for pane, xs, y, scale, colon in (
        ("clock", (310, 343, 394, 427), 211, 8, 378),
        ("setup", (99, 139, 311, 351), 220, 10, 235),
    ):
        for digit, glyph in enumerate(DIGITS):
            digit_png(output.parent / f"{pane}-digit-{digit}.png", glyph, scale)
        for dot in (13, 35):
            box(parents[pane], colon, y+dot*scale//10, scale, 8*scale//10, "#79688E")
        for position, x in enumerate(xs):
            for digit in range(10):
                objects.append(dict(type="image", parent=parents[pane], x=x, y=y,
                    w=3*scale, h=5*scale, image=f"{pane}-digit-{digit}.png",
                    bind=f"{pane}_{position}_{digit}", bind_target="visible", hidden=True))
    output.write_text(json.dumps(scene, ensure_ascii=False) + "\n")


def generate_ui(generated, *, pack=True):
    gspc = Path(os.environ.get("GSPC_EXECUTABLE", ROOT / ".tools/gsp/gspc-0.6.1/gspc"))
    scene_path = generated / "hourglass_scene.json"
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
    dynamic = ("sand_", "clock_", "setup_", "flight_")
    aliases.extend(f"#define GSP_HOURGLASS_BIND_{name.upper()} {bind}u"
                   for name, bind in binds.items() if not name.startswith(dynamic) or name == "setup_hint")
    aliases.extend(f"#define GSP_HOURGLASS_ACT_ID_{item['name'].upper()} {item['action_id']}u"
                   for item in scene["callbacks"])
    cells = list(chamber_cells())
    neck = ROWS // 2
    upper = sorted((rc for rc in cells if rc[0] < neck),
                   key=lambda rc: (neck-rc[0] + abs(rc[1]-WIDTH//2)//3, abs(rc[1]-WIDTH//2), rc[1]))
    lower = sorted((rc for rc in cells if rc[0] > neck),
                   key=lambda rc: (ROWS-1-rc[0] + abs(rc[1]-WIDTH//2)//3, abs(rc[1]-WIDTH//2), rc[1]))
    # Each counted layer must touch the floor, the rim, or a deposited grain.
    pending = lower
    lower, placed = [], set()
    while pending:
        index = next(i for i, (row, col) in enumerate(pending)
                     if row == ROWS-1 or
                     abs(tile_center(row, col)[0]-MATRIX_W//2) > frame_reach(tile_center(row+1, col)[1])-4 or
                     any((row+1, c) in placed and
                         abs(tile_center(row, col)[0]-tile_center(row+1, c)[0]) <= PITCH_X+2
                         for c in range(max(0, col-2), min(WIDTH, col+3))))
        cell = pending.pop(index)
        placed.add(cell)
        lower.append(cell)
    assert len(upper) >= GRAINS and len(lower) >= GRAINS
    def define_array(name, values):
        aliases.append(f"#define HOURGLASS_{name} {{" + ", ".join(map(str, values)) + "}")

    for name, value in (("WIDTH", WIDTH), ("ROWS", ROWS), ("GRAINS", GRAINS)):
        aliases.append(f"#define HOURGLASS_{name} {value}")
    rows = list(chamber_rows())
    assert rows == [[WIDTH-1-col for col in reversed(cols)] for cols in reversed(rows)]
    define_array("FIRST_COL", (cols[0] for cols in rows))
    define_array("LAST_COL", (cols[-1] for cols in rows))
    define_array("UPPER", (row*WIDTH+col for row,col in upper[:GRAINS]))
    define_array("LOWER", (row*WIDTH+col for row,col in lower[:GRAINS]))
    define_array("SAND_BINDS", (binds.get(f"sand_{i}", 65535) for i in range(WIDTH*ROWS)))
    flight_objects = {item["name"]: item["component_key"]
                      for item in scene["objects"] if item.get("name", "").startswith("flight_")}
    define_array("FLIGHT_KEYS", (f"{flight_objects[f'flight_{i}']}u" for i in range(FLIGHTS + DROPS)))
    define_array("FLIGHT_BINDS", (binds[f"flight_{i}"] for i in range(FLIGHTS + DROPS)))
    aliases.append(f"#define HOURGLASS_FLIGHTS {FLIGHTS}")
    aliases.append(f"#define HOURGLASS_DROPS {DROPS}")
    positions = {row*WIDTH+col: tile_center(row, col) for row, col in cells}
    define_array("CELL_X", (MATRIX_LEFT+positions[i][0]-DIAMOND_X if i in positions else 0
                            for i in range(WIDTH*ROWS)))
    define_array("CELL_Y", (MATRIX_TOP+positions[i][1]-DIAMOND_Y if i in positions else 0
                            for i in range(WIDTH*ROWS)))
    for pane in ("clock", "setup"):
        values = ["{" + ", ".join(str(binds[f"{pane}_{pos}_{digit}"]) for digit in range(10)) + "}"
                  for pos in range(4)]
        aliases.append(f"#define HOURGLASS_{pane.upper()}_DIGITS {{" + ", ".join(values) + "}")
    (generated / "hourglass_ui_ids.h").write_text("\n".join(aliases) + "\n")
    if not pack:
        return
    bundle = generated / "app.gspb"
    assembly = generated / "ui.S"
    assembly.write_text(
        '.section .rodata\n.balign 64\n.global hourglass_ui_bundle\n'
        f'hourglass_ui_bundle:\n.incbin "{bundle}"\n.balign 4\n'
        '.global hourglass_ui_bundle_size\nhourglass_ui_bundle_size:\n'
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
    with tempfile.TemporaryDirectory(prefix="mosaico-hourglass-ui-", dir=APP / "build-ui") as directory:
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
            str(COMPONENT / "app_hourglass.c"), str(generated / "ui.S"), "-o", str(elf),
        ], check=True, env={**os.environ, "TMPDIR": str(generated)})
        raw = elf.read_bytes()
    if raw[:6] != b"\x7fELF\x01\x01" or raw[18:20] != b"\xf3\x00":
        raise SystemExit("Unexpected ELF target")
    output.mkdir(parents=True, exist_ok=True)
    (output / "app.elf").write_bytes(raw)
    manifest = output / "manifest.json"
    manifest.write_text(json.dumps({
        "schema": 1, "app_id": "hourglass", "version": version, "abi": 2, "target": "esp32s31",
        "executable": "app.elf", "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
    }, indent=2) + "\n")
    print(manifest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path)
    mode.add_argument("--ui-ids", type=Path)
    mode.add_argument("--scene", type=Path, help="Expand the same scene for the native simulator")
    parser.add_argument("--version", type=int, default=1)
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
