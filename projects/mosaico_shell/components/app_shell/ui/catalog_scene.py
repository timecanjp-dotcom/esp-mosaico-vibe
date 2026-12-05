"""Place the current desktop grid and its two neighbors in one clipped strip."""
import json
from pathlib import Path
import sys

source, output = map(Path, sys.argv[1:])
scene = json.loads(source.read_text())
original = scene["objects"]
scene["font"] = str((source.parent / scene["font"]).resolve())
for item in original:
    for key in ("image", "font_charset_file"):
        if isinstance(item.get(key), str):
            item[key] = str((source.parent / item[key]).resolve())

grid_roots = {"mirror_installed", "mirror_name"}
grid_roots.update(f"app_{part}{i}" for i in range(1, 6) for part in ("tile", "label"))
width = scene["w"]
top, height = 123, 297
objects = [original[0],
    dict(type="container", parent=0, x=0, y=top, w=width, h=height, clip_children=True),
    dict(type="container", parent=1, name="catalog_strip", w=3*width, h=height,
         x=dict(default=-width, min=-2*width, max=0), y=dict(default=0, min=0, max=1))]
for page in range(3):
    # Clip each page before traversing its cards, including while it is off-screen.
    objects.append(dict(type="container", parent=2, x=page*width, y=0, w=width, h=height,
                        clip_children=True))
base = {0: 0}
pages = [{}, {}, {}]
for index, item in enumerate(original[1:], start=1):
    parent = item["parent"]
    is_root = parent == 0 and item.get("name") in grid_roots
    if not is_root and parent not in pages[1]:
        base[index] = len(objects)
        objects.append(dict(item, parent=base[parent] if parent >= 0 else -1))
        continue
    for page, mapping in enumerate(pages):
        clone = dict(item, parent=3+page if is_root else mapping[parent])
        if is_root:
            clone["y"] -= top
        if page != 1:
            for key in ("name", "bind"):
                if key in clone:
                    clone[key] = f"p{page}_{clone[key]}"
        mapping[index] = len(objects)
        objects.append(clone)
scene["objects"] = objects
output.write_text(json.dumps(scene, ensure_ascii=False) + "\n")
