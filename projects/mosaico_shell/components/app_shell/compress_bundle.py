"""Store a GSP bundle as zlib data without changing its runtime bytes."""

from pathlib import Path
import struct
import sys
import zlib

source, target = map(Path, sys.argv[1:])
bundle = source.read_bytes()
target.write_bytes(struct.pack("<I", len(bundle)) + zlib.compress(bundle, level=9))
