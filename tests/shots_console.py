"""The made-up console of host/shots.cpp: three users and their files, and pictures to send. <folder for pictures> <how many users>"""
import io, struct, sys
from pathlib import Path
from PIL import Image, ImageDraw

T, P = Path("/tmp/t"), Path(sys.argv[1])
for d in ("fake", "data", "home", "faces"): (T / d).mkdir(parents=True, exist_ok=True)
ids = [300100053, 300100054, 300100055]
(T / "home/user_list.dat").write_bytes(struct.pack("<16I", *ids, *[0] * 13))
for i, (user, name) in enumerate(zip(ids, ("Akira", "Luna", "Convidado"))):
    (T / f"fake/registro-{i}").write_text(f"{user} {name}")
    (T / f"home/{user:x}").mkdir(exist_ok=True)
    (T / f"home/{user:x}/config.dat").write_bytes(b"\1\0\0\0" + name.encode() + b"\0" * 64)
    (T / f"faces/0x{user:08x}").mkdir(exist_ok=True)
    if i < 2: Image.radial_gradient("L").resize((440, 440)).convert("RGB").point(lambda v, i=i: v // (i + 1)).save(T / f"faces/0x{user:08x}/avatar.png")
(T / f"fake/nome-{ids[0]}").write_text("Akira")
(T / "fake/tela").write_text("100")
for i in range(int(sys.argv[2]) - 3):   # (more users, for the page that lists them)
    (T / f"fake/registro-{i + 3}").write_text(f"{ids[2] + i + 1} Perfil {i + 4}")
sys.path.insert(0, "/tests")
from saves import Saves
s, acc = Saves(T), lambda place: 0x1122334455667700 + place
games = [("PPSA00001", "Aventura no Vale", "#0f766e"), ("PPSA00002", "Corrida Total 5", "#b91c1c"), ("CUSA00003", "Reino Perdido: Edição Completa do Jogo", "#4338ca"),
         ("PPSA00004", "Futebol 26", "#15803d"), ("PPSA00005", "Sem capa", None), ("PPSA00006", "Espaço Profundo", "#1e293b"), ("PPSA00007", "Ninja da Lua", "#7e22ce")]
for n, (title, name, colour) in enumerate(games):
    s.game(title, name)
    for k in range(1 + n % 3): s.add(ids[0], acc(0), title, f"slot{k}", {"a.dat": b"of Akira" * 9000 * (n + 1)}, ps4=title[0] == "C", sub=f"Capítulo {k + 1}: 42% completo")
    if colour:
        (T / "capas" / title).mkdir()
        im = Image.new("RGB", (512, 512), colour); ImageDraw.Draw(im).ellipse((130, 130, 380, 380), outline="white", width=22); im.save(T / f"capas/{title}/icon0.png")
own = T / f"user/{ids[0]:08x}/savedata_prospero_meta/user/PPSA00005/slot0_icon0.png"; own.parent.mkdir(parents=True)   # (its game's is gone, the save's is there)
im = Image.new("RGB", (688, 388), "#a16207"); ImageDraw.Draw(im).rectangle((244, 94, 444, 294), outline="white", width=22); im.save(own)
s.add(ids[1], acc(1), "PPSA00001", "slot0", {"b": b"of Luna"}, size=1 << 20)
s.make_db(ids[2]); (T / f"user/{ids[2]:08x}").mkdir()   # (no saves, but a list for them: without one the service copies nothing, see test.py)
from modulo_falso import KINDS, pictures   # (made-up cups: the real ones are only on the console)
def cup(colour, side):
    im = Image.new("RGBA", (side * 4, side * 4)); d, u = ImageDraw.Draw(im), side * 4 / 100
    box = lambda *b: [v * u for v in b]
    d.ellipse(box(12, 18, 88, 56), outline=colour, width=int(7 * u)); d.pieslice(box(24, -30, 76, 66), 0, 180, fill=colour); d.rectangle(box(44, 60, 56, 82), fill=colour); d.rectangle(box(28, 80, 72, 92), fill=colour)
    out = io.BytesIO(); im.resize((side, side), Image.LANCZOS).save(out, "PNG"); return out.getvalue()
(T / "fake/figuras.rco").write_bytes(pictures([(n, [cup(c, 65), cup(c, 119)]) for n, c in zip(KINDS, ("#a9c4e8", "#e0b13c", "#b9bec6", "#c07a45"))]))
P.mkdir(exist_ok=True)
for n, colour in enumerate(("#c2410c", "#1d4ed8", "#15803d", "#7e22ce", "#be123c", "#0e7490", "#a16207", "#334155")):
    ims = []
    for k in range(1 if n % 3 == 1 else 8):
        im = Image.new("RGB", (500, 400), colour)
        ImageDraw.Draw(im).ellipse((120 + 20 * k, 90, 300 + 20 * k, 270), fill="white")
        ims.append(im)
    ims[0].save(P / f"{n}.gif", save_all=True, append_images=ims[1:], duration=80, loop=0)
