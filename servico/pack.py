"""pack.py <app folder> <out>: the app as installer.c carries it (the layout is described there)."""
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import sys
import zlib
from pathlib import Path

app = Path(sys.argv[1])
raw = b""
for file in sorted(p for p in app.rglob("*") if p.is_file()):
    name, data = file.relative_to(app).as_posix().encode(), file.read_bytes()
    assert len(name) < 256
    raw += struct.pack("<H", len(name)) + name + struct.pack("<I", len(data)) + data
deflate = zlib.compressobj(9, zlib.DEFLATED, -15)
Path(sys.argv[2]).write_bytes(struct.pack("<II", len(raw), zlib.crc32(raw)) + deflate.compress(raw) + deflate.flush())
