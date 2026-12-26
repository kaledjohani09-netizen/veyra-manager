"""What the console shows while the app starts: app/assets/pic1.dds, the logo on black, from logo-grande.png.
SPDX-License-Identifier: GPL-3.0-or-later"""
import struct
from pathlib import Path
import numpy as np
from PIL import Image

HERE, W, H, TALL = Path(__file__).parent, 3840, 2160, 520
logo = Image.open(HERE / "logo-grande.png").convert("L").point(lambda v: 0 if v < 24 else min(255, v + 4))
logo = logo.crop(logo.getbbox()); logo = logo.resize((round(logo.width * TALL / logo.height), TALL), Image.LANCZOS)
page = Image.new("L", (W, H)); page.paste(logo, ((W - logo.width) // 2, (H - TALL) // 2))

# BC7, as the console wants it. Every block is mode 6 from black to white (16 steps); turned round when its first pixel is a light one, which may only have 3 bits.
step = ((np.asarray(page, dtype=np.uint64) * 15 + 127) // 255).reshape(H // 4, 4, W // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
turned = step[:, 0] > 7
step = np.where(turned[:, None], 15 - step, step)
ends = lambda first: 64 | sum(127 << at for at in ((7, 21, 35) if first else (14, 28, 42))) | 127 << 49 | 127 << 56 | 1 << 63
low = np.where(turned, np.uint64(ends(True)), np.uint64(ends(False)))
high = np.uint64(1) | step[:, 0] << np.uint64(1)
for i in range(1, 16): high |= step[:, i] << np.uint64(4 * i)
head = struct.pack("<4s7I44x8I5I", b"DDS ", 124, 0xa1007, H, W, W * H, 1, 1, 32, 4, 0x30315844, 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0) + struct.pack("<5I", 98, 3, 0, 1, 1)
(HERE / "pic1.dds").write_bytes(head + np.stack([low, high], 1).astype("<u8").tobytes())

seen = np.asarray(Image.open(HERE / "pic1.dds").convert("RGBA")).astype(int)
assert seen.shape == (H, W, 4) and (seen[..., 3] == 255).all() and abs(seen[..., :3] - np.asarray(page)[..., None]).max() <= 12   # (the 16 steps are up to 20 apart)
