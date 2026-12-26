"""The icon that goes after the name, drawn here (it isn't Sony's): app/assets/icons/verificado.png, 128 px."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

N, OUT = 1024, Path(__file__).parent / "icons"

def ring(n, r0, r1):
    return [((.5 + (r1 if i % 2 else r0) * math.cos(math.radians(180 * i / n - 90))) * N,
             (.5 + (r1 if i % 2 else r0) * math.sin(math.radians(180 * i / n - 90))) * N) for i in range(2 * n)]

def at(*xy): return [(x * N, y * N) for x, y in xy]
def disc(d, x, y, r, c): d.ellipse(((x - r) * N, (y - r) * N, (x + r) * N, (y + r) * N), fill=c)

def verificado(d):
    d.polygon(ring(12, .48, .405), fill="#2f8bff")
    d.line(at((.30, .52), (.445, .66), (.71, .37)), fill="white", width=int(.095 * N), joint="curve")
    for x, y in ((.30, .52), (.71, .37)): disc(d, x, y, .047, "white")

OUT.mkdir(exist_ok=True)
im = Image.new("RGBA", (N, N), (0, 0, 0, 0))
verificado(ImageDraw.Draw(im))
# (scaled with the colour multiplied by the alpha: no dark edge)
im.convert("RGBa").resize((128, 128), Image.LANCZOS).convert("RGBA").save(OUT / "verificado.png")
