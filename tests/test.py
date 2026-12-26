"""test.py <service built for the PC> <app folder> <part>: the service with a made-up console.
SPDX-License-Identifier: GPL-3.0-or-later"""
import io, json, os, re, shutil, socket, struct, subprocess, sys, time, urllib.error, urllib.parse, urllib.request, zlib
from pathlib import Path
from PIL import Image, ImageDraw

service, app, part = sys.argv[1], Path(sys.argv[2]), sys.argv[3]   # part: "fotos", "ruins", "nomes", "saves", "usb", "trofeus", "escolhas" or "tela"
T = Path("/tmp/t")
shutil.rmtree(T, ignore_errors=True)
for d in ("fake", "data", "home/11e30a71", "faces/0x11e30a71"): (T / d).mkdir(parents=True)
ME, OTHER, THIRD = 300100053, 300100055, 300100057   # signed in; not; and one only the registry has
(T / "home/user_list.dat").write_bytes(struct.pack("<16I", ME, 0, OTHER, *[0] * 13) + struct.pack("<I", 300100056))
(T / f"home/{OTHER:x}").mkdir(exist_ok=True)
(T / f"home/{OTHER:x}/config.dat").write_bytes(b"\1\0\0\0Luna\0" + b"x" * 60)
(T / f"faces/0x{ME:08x}").mkdir(exist_ok=True)
ONLINE = T / f"faces/0x{ME:08x}/online.json"
BEFORE = '{"firstName":"A","lastName":"","isOfficiallyVerified":false,"note":"é"}'
ONLINE.write_text(BEFORE)
(T / "fake/klog").write_text("por que nao abriu\n")
Image.new("RGB", (8, 8), "red").save(T / f"faces/0x{ME:08x}/avatar.png")
(T / f"fake/nome-{ME}").write_text('Ak"ira')
(T / "fake/registro-0").write_text(f'{ME} Ak"ira'); (T / "fake/registro-2").write_text(f"{OTHER} Luna")
(T / "fake/registro-1").write_text("0 "); (T / "fake/registro-3").write_text("-1 "); (T / "fake/registro-15").write_text(f"{THIRD} José")
screen = lambda pid: (T / "fake/tela").write_text(str(pid))
events = lambda: (T / "fake/eventos").read_text().split("\n")[:-1] if (T / "fake/eventos").exists() else []
log = lambda: (T / "work/log.txt").read_text()

def ask(path, body=None, headers={"X-Veyra": "1"}, host="127.0.0.1"):
    r = urllib.request.Request(f"http://{host}:8097{path}", data=body, headers=headers, method="GET" if body is None else "POST")
    try:
        with urllib.request.urlopen(r, timeout=60) as a: return a.status, a.read()
    except urllib.error.HTTPError as e: return e.code, e.read()

def state(): return json.loads(ask("/api/estado")[1])

def until(what, check, seconds=15):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if check(): return
        except (OSError, urllib.error.URLError): pass
        time.sleep(.1)
    print(log(), events(), sep="\n")
    raise SystemExit("FAIL " + what)

def passed(what): print("PASS", what, flush=True)
def warned(why):   # that the screen goes black, some time before it did
    lines = log().splitlines(); at = lambda l: float(l[1:].split("]")[0]); k = max(i for i, l in enumerate(lines) if why in l)
    assert 1 <= at(lines[k]) - max(at(l) for l in lines[:k] if "aviso: " in l and "tela vai ficar preta" in l) < 5, lines[max(0, k - 9):k + 1]
def start(): return subprocess.Popen([service])

class Module:
    """What modulo.c does, seen from the service."""
    def __init__(self, version="V1"):
        self.s, self.version, self.t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM), version, 0
        self.s.connect(("127.0.0.1", 9062)); self.s.settimeout(1)
    def beat(self, moving=True):
        self.t += moving
        self.s.send(f"T{self.version} {self.t}".encode())
        try: return self.s.recv(4096).decode()
        except (TimeoutError, OSError): return None
    def say(self, text): self.s.send(text.encode())

# ---- pictures ----
def frames(n, size=(300, 200), mode="RGBA"):
    out = []
    for k in range(n):
        im = Image.new(mode, size, (20 * k % 255, 40, 90, 255)[:len(mode)])
        ImageDraw.Draw(im).ellipse((60 + 8 * k, 60, 120 + 8 * k, 120), fill=(255, 220, 0, 255)[:len(mode)])
        out.append(im)
    return out
def saved(ims, kind, **more):
    b = io.BytesIO(); ims[0].save(b, kind, save_all=len(ims) > 1, append_images=ims[1:], **more) if len(ims) > 1 else ims[0].save(b, kind, **more)
    return b.getvalue()
def square(im):
    im = im.convert("RGBA"); s = min(im.size); x, y = (im.width - s) // 2, (im.height - s) // 2
    return im.crop((x, y, x + s, y + s))
def near(a, b, most=6):
    a, b = a.convert("RGBA"), b.convert("RGBA").resize(a.size, Image.BOX)
    d = [abs(p - q) for p, q in zip(a.tobytes(), b.tobytes())]
    return sum(d) / len(d) < most
def check(data, want, waits=None, still=False):
    """Sent, converted, and every frame the one a full reader (Pillow) sees in the original."""
    code, said = ask("/api/foto", data)
    said = json.loads(said)
    assert code == 200, said
    out = ask("/api/foto?foto=" + said["id"])[1]
    im, mini = Image.open(io.BytesIO(out)), Image.open(io.BytesIO(ask("/api/mini?foto=" + said["id"])[1]))
    im.load(), mini.load()
    assert out[37:41] == b"acTL" and im.size[0] == im.size[1] <= 440, im.size
    assert said["quadros"] == (1 if still else len(want)) and im.n_frames == (2 if still else len(want)), (said, im.n_frames, len(want))
    at = 8
    while at < len(out):   # every frame whole, every checksum right
        n, kind = struct.unpack(">I4s", out[at:at + 8]); body = out[at + 8:at + 8 + n]
        assert zlib.crc32(kind + body) == struct.unpack(">I", out[at + 8 + n:at + 12 + n])[0]
        if kind == b"fcTL": assert struct.unpack(">4I", body[4:20]) == (*im.size, 0, 0)
        at += 12 + n
    for k, w in enumerate(want):
        im.seek(k)
        assert near(im, square(w)), (k, "looks different")
        if waits: assert abs(im.info["duration"] - waits[k]) <= 1, (k, im.info["duration"], waits[k])
    assert near(mini, square(want[0]))
    return said["id"]

screen(100)
one = start()
until("the service answers", lambda: state()["usuarios"])
got = state()
assert [(u["id"], u["nome"], u["foto"]) for u in got["usuarios"]] == [(ME, 'Ak"ira', ""), (OTHER, "Luna", ""), (THIRD, "José", "")], got
assert got["estado"] == 0 and got["fotos"] == [] and re.fullmatch(r"http://[\d.]+:8097|", got["endereco"])
until("the icon", lambda: "instalado! O ícone está em Mídia" in log())
assert {p.relative_to(T / "data/veyra-manager/app/PPSA97243") for p in (T / "data/veyra-manager/app/PPSA97243").rglob("*")} >= {p.relative_to(app) for p in app.rglob("*")}
assert ask(f"/api/original?usuario={ME}")[1][:4] == b"\x89PNG" and ask(f"/api/original?usuario={OTHER}")[0] == 404
assert b"Enviar para o PS5" in ask("/")[1]
passed("users, their names, the app installed, the phone's page")

until("the module goes in", lambda: events() == ["entrou 100"])
m = Module()
assert m.beat() == "U"
until("on", lambda: m.beat() is not None and state()["estado"] == 1)
passed("the module goes into the home screen")

gif = frames(6)
if part == "fotos":
    a = check(saved(gif, "GIF", duration=[50, 70, 200, 40, 90, 120], loop=0, disposal=2), gif, [50, 70, 200, 40, 90, 120])
    check(saved(gif, "GIF", duration=80, loop=0, optimize=True), gif, [80] * 6)
    clear = []
    for k in range(5):
        im = Image.new("RGBA", (120, 160)); ImageDraw.Draw(im).rectangle((10 * k, 40, 10 * k + 40, 90), fill=(255, 0, 0, 255)); clear.append(im)
    check(saved(clear, "GIF", duration=100, disposal=2), clear)
    print("  gif ok", flush=True)
    b = check(saved(gif, "PNG", duration=60), gif, [60] * 6)
    for blend, disposal in ((0, 0), (1, 0), (0, 1), (1, 2), (0, 2)):
        data = saved(gif, "PNG", duration=60, blend=blend, disposal=disposal)
        r = Image.open(io.BytesIO(data)); want = []
        for k in range(r.n_frames): r.seek(k); want.append(r.convert("RGBA").copy())
        check(data, want)
    check(saved(gif, "PNG", duration=60, default_image=True), gif[1:])   # the picture for those who can't play it isn't a frame
    few = [f.convert("P") for f in frames(4, mode="RGB")]
    check(saved(few, "PNG", duration=100), few)
    print("  apng ok", flush=True)
    big = frames(1, (900, 700), "RGB")
    check(saved(big, "JPEG", quality=95), big, still=True)
    c = check(saved(frames(1, (64, 90)), "PNG"), frames(1, (64, 90)), still=True)
    check(saved(frames(1), "GIF"), frames(1), still=True)
    passed("GIF, animated PNG, PNG and JPEG")

    # ---- the square that was asked for: wide and tall, still and moving, and beyond the edges ----
    def cut(im, x, y, side):
        w, h = im.size; s = max(min(64, w, h), min(min(w, h), min(w, h) * side // 10000)); l, t = (min(max(m * n // 10000 - s // 2, 0), n - s) for m, n in ((x, w), (y, h)))
        return im.convert("RGBA").crop((l, t, l + s, t + s))
    for size in ((300, 200), (200, 340)):
        ims = frames(4, size)
        for x, y, side in ((3000, 5000, 10000), (2500, 4000, 5000), (0, 0, 4000), (10000, 10000, 2500), (-99999, 999999, 7000), (5000, 5000, 1), (5000, 5000, 999999)):
            for kind in ("GIF", "PNG"):
                said = json.loads(ask(f"/api/foto?x={x}&y={y}&lado={side}", saved(ims, kind, duration=80))[1])
                im = Image.open(io.BytesIO(ask("/api/foto?foto=" + said["id"])[1])); im.seek(2)
                assert near(im, cut(ims[2], x, y, side), 4), (size, x, y, side, kind, im.size)
                ask("/api/apagar?foto=" + said["id"], b"")
    assert json.loads(ask("/api/foto?x=abc&y=&lado=-5", saved(gif, "GIF"))[1])["quadros"] == 6
    passed("the part of the picture that was chosen")

    long = frames(150, (460, 460), "RGB")
    code, said = ask("/api/foto", saved(long, "GIF", duration=40)); said = json.loads(said)
    im = Image.open(io.BytesIO(ask("/api/foto?foto=" + said["id"])[1]))
    assert code == 200 and im.n_frames == 150 and im.size[0] ** 2 * 4 * 150 <= 32 << 20 and im.size[0] >= 128, (said, im.size)
    tiny = [Image.new("P", (130, 130), k % 7) for k in range(1100)]
    code, said = ask("/api/foto", saved(tiny, "GIF", duration=20, optimize=False)); said = json.loads(said)
    im = Image.open(io.BytesIO(ask("/api/foto?foto=" + said["id"])[1]))
    total = 0
    for k in range(im.n_frames): im.seek(k); total += im.info["duration"]
    assert code == 200 and im.n_frames * im.size[0] ** 2 * 4 <= 32 << 20 and total == 1100 * 20, (code, said, im.size, total)
    print("  1100 frames ->", im.n_frames, "of", im.size, "in", total, "ms", flush=True)
    passed("long animations fit in the home screen's memory")
    one.terminate()
    raise SystemExit(0)
if part == "ruins":
    big = frames(1, (900, 700), "RGB")
    check(saved(big, "JPEG", quality=95), big, still=True)
    count = len(state()["fotos"])
    whole = saved(gif, "GIF", duration=80); png = saved(gif, "PNG", duration=80)
    for bad in (b"x", b"hello" * 100, b"GIF89a" + b"\0" * 100, b"GIF89a\xff\xff\xff\xff" + b"\x80" * 200, png[:200], b"\x89PNG\r\n\x1a\n" + b"\xff" * 200):
        code, said = ask("/api/foto", bad)
        assert code == 422 and json.loads(said)["erro"], (bad[:12], code, said)
    import random
    random.seed(1)
    for k in range(400):   # damaged files: an answer, never a crash (this build has the address checks on)
        data = bytearray(random.choice((whole, png, saved(big, "JPEG") if k % 40 == 0 else png)))
        for _ in range(random.randint(1, 12)): data[random.randrange(6, len(data))] = random.randrange(256)
        if k % 5 == 0: data = data[:random.randrange(60, len(data))]
        code, said = ask("/api/foto", bytes(data))
        assert code in (200, 422, 409), code
        if code == 200: assert ask("/api/apagar?foto=" + json.loads(said)["id"], b"")[0] == 200
    assert one.poll() is None and len(state()["fotos"]) == count
    assert not [p for p in (T / "work/fotos").iterdir() if ".meio" in p.name] and len(list((T / "work/fotos").iterdir())) == 2 * count
    passed("files that aren't pictures, and 400 damaged ones")
    one.terminate()
    raise SystemExit(0)
two = one
if part == "nomes":
    # ---- names ----
    name = lambda user, text: ask(f"/api/nome?usuario={user}&nome={urllib.parse.quote(text)}", b"")
    names = lambda: [(u["nome"], u["antes"]) for u in state()["usuarios"]]
    mine = socket.gethostbyname(socket.gethostname())
    code, said = name(ME, "Nova Ação & 100%"[:14])
    assert code == 200 and "Feche o app" in json.loads(said)["aviso"], said
    assert names()[0] == ("Nova Ação & 10", 'Ak"ira') and (T / "fake/registro-0").read_text() == f"{ME} Nova Ação & 10"
    assert json.loads(ONLINE.read_text()) == {**json.loads(BEFORE), "firstName": "Nova Ação & 10", "isOfficiallyVerified": "false"}
    assert name(OTHER, "Luna Maria 12345")[0] == 200 and (T / "fake/registro-2").read_text() == f"{OTHER} Luna Maria 12345"
    assert name(THIRD, "Zé")[0] == 200 and names()[1:] == [("Luna Maria 12345", "Luna"), ("Zé", "José")]
    until("restarted once for the names", lambda: (m.beat(), events())[1][-2:] == ["encerrou 100", "entrou 101"])
    m = Module(); until("on", lambda: m.beat() is not None and state()["estado"] == 1)
    for bad in ("", " a", "a ", "x" * 17, "ç" * 9, "a\nb", "\x7f"): assert name(ME, bad)[0] == 400, bad
    assert ask(f"/api/nome?usuario={ME}&nome=%c3", b"")[0] == 400 and ask(f"/api/nome?usuario={ME}&nome=%ff%fe", b"")[0] == 400
    assert name(7, "x")[0] == 404 and ask(f"/api/nome?usuario={ME}&nome=x", b"", host=mine)[0] == 403
    (T / "fake/recusa").touch(); assert name(OTHER, "Nada")[0] == 500 and names()[1][0] == "Luna Maria 12345"; (T / "fake/recusa").unlink()
    assert name(ME, "Outro")[0] == 200 and names()[0] == ("Outro", 'Ak"ira')   # the first one is what is kept
    for user, text in ((ME, 'Ak"ira'), (OTHER, "Luna"), (THIRD, "José")): assert name(user, text)[0] == 200
    assert names() == [('Ak"ira', ""), ("Luna", ""), ("José", "")]
    assert json.loads(ONLINE.read_text()) == {**json.loads(BEFORE), "isOfficiallyVerified": "false"}
    until("restarted again for them", lambda: (m.beat(), events())[1][-2:] == ["encerrou 101", "entrou 102"])
    warned("reiniciar pelo nome"); assert log().count("tela vai ficar preta") == 2   # once for each
    m = Module(); until("on", lambda: m.beat() is not None and state()["estado"] == 1)
    passed("names: signed in or not, kept, refused, back to the first")
    one.terminate()
    raise SystemExit(0)
if part == "saves":
    from saves import Saves
    s = Saves(T); account = lambda place: 0x1122334455667700 + place; mine = socket.gethostbyname(socket.gethostname())
    ACC = {ME: account(0), OTHER: account(2), THIRD: account(15)}
    listed = lambda user: {(g["id"], g["ps4"]): g for g in json.loads(ask(f"/api/saves?usuario={user}")[1])["jogos"]}
    copy = lambda a, b, title, kind="ps5": ask(f"/api/saves/copiar?de={a}&usuario={b}&jogo={title}&tipo={kind}", b"")
    undo = lambda user, title, kind="ps5": ask(f"/api/saves/voltar?usuario={user}&jogo={title}&tipo={kind}", b"")
    snap = lambda user: {str(p.relative_to(T)): p.read_bytes() for d in ("savedata", "savedata_prospero") for p in (T / f"user/{user:08x}/{d}").rglob("*") if p.is_file()}
    assert listed(ME) == {} and copy(ME, OTHER, "PPSA00001")[0] == 409
    s.game("PPSA00001", 'Jogo "Um"'); s.game("CUSA00001", "Jogo Quatro")
    big = os.urandom(3 << 20)
    for name, sub in (("auto", "Capítulo 3"), ("slot1", "")): s.add(ME, ACC[ME], "PPSA00001", name, {"a.dat": name.encode() + big, "x/y/z.bin": b"deep"}, block=name == "auto", sub=sub)
    s.add(OTHER, ACC[OTHER], "PPSA00001", "slot1", {"old.dat": b"of the other"}, sub="Início", size=5 << 20)
    s.add(OTHER, ACC[OTHER], "PPSA00001", "mine", {"m": b"stays"})
    (s.folder(ME, "PPSA00001") / "sdimg_sce_bu_auto").write_bytes(b"\2 the console's second copy")
    s.add(ME, ACC[ME], "CUSA00001", "SAVE1", {"s": b"ps4 of me"}, ps4=True); s.add(OTHER, ACC[OTHER], "CUSA00001", "SAVE1", {"t": b"ps4 of other"}, ps4=True)
    s.add(ME, ACC[ME], "CUSA00002", "A", {"s": b"1"}, ps4=True)
    (T / "capas/PPSA00001").mkdir(); Image.new("RGB", (8, 8), "blue").save(T / "capas/PPSA00001/icon0.png")
    got = listed(ME); g = got["PPSA00001", False]
    assert set(got) == {("PPSA00001", False), ("CUSA00001", True), ("CUSA00002", True)}, got
    assert g["nome"] == 'Jogo "Um"' and g["partes"] == 2 and sorted(g["itens"]) == ["Capítulo 3", "Titulo PPSA00001"] and g["em"] == [OTHER] and not g["voltar"] and g["idade"] < 60 and g["kib"] > 6000, g
    assert got["CUSA00002", True]["nome"] == "Titulo CUSA00002" and got["CUSA00002", True]["em"] == [] and listed(THIRD) == {}
    assert ask("/api/capa?jogo=PPSA00001")[1][:4] == b"\x89PNG" and ask("/api/capa?jogo=PPSA00002")[0] == 404 and ask("/api/capa?jogo=../../../x")[0] == 404
    face = lambda title, name, kind="savedata_prospero_meta": T / f"user/{ME:08x}/{kind}/user/{title}/{name}_icon0.png"   # without the game's, a save's
    for title, name, kind, age in (("PPSA00002", "old", "savedata_prospero_meta", 90), ("PPSA00002", "new", "savedata_prospero_meta", 10), ("PPSA00002", "older", "savedata_prospero_meta", 99),
                                   ("PPSA00001", "slot", "savedata_prospero_meta", 0), ("CUSA00002", "A", "savedata_meta", 0)):
        p = face(title, name, kind); p.parent.mkdir(parents=True, exist_ok=True); p.write_text(f"{title} {name}"); os.utime(p, (time.time() - age,) * 2)
    cover = lambda title, user=ME, **more: ask(f"/api/capa?usuario={user}&jogo={title}", **more)
    assert cover("PPSA00002") == (200, b"PPSA00002 new") and cover("PPSA00001")[1][:4] == b"\x89PNG", cover("PPSA00002")
    assert cover("CUSA00002&tipo=ps4") == (200, b"CUSA00002 A") and cover("CUSA00002")[0] == cover("PPSA00002", OTHER)[0] == cover("PPSA00002", 7)[0] == 404
    assert cover("PPSA00002", host=mine)[0] == 404 and cover("PPSA00001", host=mine)[0] == 200   # a save's is not for the network
    assert ask(f"/api/saves?usuario={ME}", host=mine)[0] == 404 and ask("/api/saves?usuario=7")[0] == 404
    passed("the saves of each profile")

    mine_before, before, rows = snap(ME), snap(OTHER), s.rows(OTHER)
    def same(): return snap(OTHER) == before and s.rows(OTHER) == rows and snap(ME) == mine_before
    code, said = copy(ME, OTHER, "PPSA00001"); assert code == 200, (said, log())
    files, own, owner = s.read(OTHER, "PPSA00001", "slot1")   # had one: only what is inside
    assert files == {"a.dat": b"slot1" + big, "x/y/z.bin": b"deep"} and owner == (ACC[OTHER], OTHER) and own["sce_sys/keystone"] == b"key of %d" % OTHER
    files, own, owner = s.read(OTHER, "PPSA00001", "auto")    # hadn't: whole, and theirs now
    assert files["a.dat"] == b"auto" + big and owner == (ACC[OTHER], OTHER)
    assert s.read(OTHER, "PPSA00001", "mine")[0] == {"m": b"stays"} and snap(ME) == mine_before
    now = {x["dir_name"]: x for x in s.rows(OTHER)}
    assert set(now) == {"auto", "slot1", "mine"} and len({x["id"] for x in now.values()}) == 3
    new = now["auto"]; assert (new["user_id"], new["account_id"], new["sub_title"], new["new_thing"], new["cloud_revision"], new["cloud_icon_url"], new["faked_owner"]) == (OTHER, ACC[OTHER], "Capítulo 3", "n", 0, "", 0), new
    assert listed(OTHER)["PPSA00001", False]["voltar"] and listed(ME)["PPSA00001", False]["em"] == [OTHER]
    assert not list((T / "work/saves/aberto").iterdir()) and not list((T / "work/saves/dentro").iterdir()) and not list((T / "work/saves/arquivos").iterdir())
    passed("copied to one who had some of them")

    s.folder(ME, "PPSA00001").joinpath("sdimg_slot1").write_bytes(__import__("saves").image(False, ACC[ME], ME, {"a.dat": b"later"}))
    assert copy(ME, OTHER, "PPSA00001")[0] == 200 and s.read(OTHER, "PPSA00001", "slot1")[0] == {"a.dat": b"later"}
    assert undo(OTHER, "PPSA00001")[0] == 200 and s.read(OTHER, "PPSA00001", "slot1")[0]["a.dat"] == b"slot1" + big   # one copy at a time
    assert undo(OTHER, "PPSA00001")[0] == 200 and snap(OTHER) == before and s.rows(OTHER) == rows and undo(OTHER, "PPSA00001")[0] == 409
    mine_before = snap(ME)
    passed("and back to what was there before each copy")

    (T / f"user/{THIRD:08x}").mkdir(); code, said = copy(ME, THIRD, "PPSA00001")   # (the console makes this one with the user)
    assert code == 409 and "nenhum save de PS5" in json.loads(said)["erro"] and not list((T / f"user/{THIRD:08x}").iterdir())
    s.make_db(THIRD); assert copy(ME, THIRD, "PPSA00001")[0] == 200
    assert s.read(THIRD, "PPSA00001", "slot1")[2] == s.read(THIRD, "PPSA00001", "auto")[2] == (ACC[THIRD], THIRD) and len(s.rows(THIRD)) == 2
    assert undo(THIRD, "PPSA00001")[0] == 200 and s.rows(THIRD) == [] and not s.folder(THIRD, "PPSA00001").exists() and listed(THIRD) == {}
    passed("to one who had none, and away again")

    old = s.read(OTHER, "CUSA00001", "SAVE1", True); assert copy(ME, OTHER, "CUSA00001", "ps4")[0] == 200
    files, own, owner = s.read(OTHER, "CUSA00001", "SAVE1", True); assert files == {"s": b"ps4 of me"} and own == old[1] and owner == (ACC[OTHER], OTHER)
    assert undo(OTHER, "CUSA00001", "ps4")[0] == 200 and s.read(OTHER, "CUSA00001", "SAVE1", True) == old
    code, said = copy(ME, OTHER, "CUSA00002", "ps4"); assert code == 409 and "PS4" in json.loads(said)["erro"]
    s.add(ME, ACC[ME], "PPSA00003", "a", {"s": big}); s.add(OTHER, ACC[OTHER], "PPSA00003", "a", {"s": b"1"})
    code, said = copy(ME, OTHER, "PPSA00003"); assert code == 409 and "menor" in json.loads(said)["erro"] and s.read(OTHER, "PPSA00003", "a")[0] == {"s": b"1"}
    mine_before, before, rows = snap(ME), snap(OTHER), s.rows(OTHER)
    passed("PS4 games, where the other has the save; and one too small")

    for trouble in ("cheio", "nao-abre", "bloco-recusa"):
        (T / "fake" / trouble).touch(); code, said = copy(ME, OTHER, "PPSA00001"); (T / "fake" / trouble).unlink()
        assert code == 409 and json.loads(said)["erro"] and same() and not listed(OTHER)["PPSA00001", False]["voltar"], (trouble, said, log())
    for a, b, title in ((ME, ME, "PPSA00001"), (ME, OTHER, "PPSA99999"), (ME, OTHER, "../../x"), (ME, 7, "PPSA00001"), (7, ME, "PPSA00001"), (0, ME, "PPSA00001")): assert copy(a, b, title)[0] in (404, 409)
    assert ask(f"/api/saves/copiar?de={ME}&usuario={OTHER}&jogo=PPSA00001", b"", host=mine)[0] == 403 and same()
    whole = s.folder(OTHER, "PPSA00001") / "sdimg_slot1"; small = whole.read_bytes()[:0x8000] + b"not a tar at all"; whole.write_bytes(small); before = snap(OTHER)
    assert copy(ME, OTHER, "PPSA00001")[0] == 409 and same(), log()
    (T / "fake/nao-fecha").touch(); assert copy(ME, OTHER, "PPSA00001")[0] == 409 and same(); (T / "fake/nao-fecha").unlink()
    code, said = copy(ME, OTHER, "PPSA00001"); assert code == 409 and "Reinicie" in json.loads(said)["erro"] and same()
    passed("anything that fails leaves both as they were")

    # The registry that tells only some callers (14.23 told ours nothing), then one that tells nobody: the account is in the user's own saves.
    s.add(OTHER, 0x99, "PPSA00008", "x", {"s": b"left by another program"})
    for only, came in (("2", "do registro"), ("9", "dos saves")):
        (T / "fake/registro-so").write_text(only); before = one; one = start(); until("the next copy", lambda: before.poll() == 0 and state()["usuarios"] and "registro, jeito 2" in log())
        title = "PPSA0001" + only; s.add(ME, ACC[ME], title, "a", {"s": only.encode()})
        assert copy(ME, OTHER, title)[0] == 200 and f"a conta de {OTHER} veio {came}" in log(), log()
        assert s.read(OTHER, title, "a")[::2] == ({"s": only.encode()}, (ACC[OTHER], OTHER)) and [x["account_id"] for x in s.rows(OTHER) if x["title_id"] == title] == [ACC[OTHER]]
    assert "registro, jeito 0: 0 usuarios (0xfffffffb)" in log() and [u["nome"] for u in state()["usuarios"]] == ['Ak"ira', "Luna"]
    (T / "home/user_list.dat").write_bytes(struct.pack("<16I", ME, OTHER, THIRD, *[0] * 13))   # (one with a list, and nothing in it)
    code, said = copy(ME, THIRD, "PPSA00019"); assert code == 409 and "salve uma vez" in json.loads(said)["erro"] and s.rows(THIRD) == [], said
    passed("the account, whatever the registry says")
    one.terminate()
    raise SystemExit(0)
if part == "usb":
    from saves import Saves
    s = Saves(T); account = lambda place: 0x1122334455667700 + place; mine = socket.gethostbyname(socket.gethostname())
    ACC = {ME: account(0), OTHER: account(2), THIRD: account(15)}
    post = lambda what, **q: ask(f"/api/{what}?{urllib.parse.urlencode(q)}", b"")
    usb = lambda: json.loads(ask("/api/backups")[1])
    put = lambda user, id, title, kind="ps5": post("backup/guardar", usuario=user, backup=id, jogo=title, tipo=kind)
    get = lambda user, id, title, kind="ps5": post("backup/restaurar", usuario=user, backup=id, jogo=title, tipo=kind)
    new = lambda user, looks=1: json.loads(post("backup/novo", usuario=user, perfil=looks)[1])["id"]
    undo = lambda user, title, kind="ps5": post("saves/voltar", usuario=user, jogo=title, tipo=kind)
    snap = lambda user: {str(p.relative_to(T)): p.read_bytes() for d in ("savedata", "savedata_prospero") for p in (T / f"user/{user:08x}/{d}").rglob("*") if p.is_file()}
    why = lambda got: json.loads(got[1])["erro"]
    s.game("PPSA00001", 'Jogo "Um"')
    big = os.urandom(3 << 20)
    for name in ("auto", "slot1"): s.add(ME, ACC[ME], "PPSA00001", name, {"a.dat": name.encode() + big}, block=name == "auto", sub="Capítulo")
    s.add(ME, ACC[ME], "CUSA00001", "SAVE1", {"s": b"ps4 of me"}, ps4=True); s.add(ME, ACC[ME], "CUSA00001", "SAVE2", {"s": b"two"}, ps4=True)
    face = T / f"user/{ME:08x}/savedata_prospero_meta/user/PPSA00001/auto_icon0.png"; face.parent.mkdir(parents=True); face.write_bytes(b"picture")
    U = T / "fake/usb"
    assert usb() == {"usb": False, "livre": 0, "backups": []}
    code, said = post("backup/novo", usuario=ME, perfil=1); assert code == 409 and "Conecte um USB" in json.loads(said)["erro"]
    U.mkdir(); assert usb()["usb"] and usb()["backups"] == []
    photo = json.loads(ask("/api/foto", saved(gif, "GIF", duration=80))[1])["id"]
    assert post("usar", usuario=ME, foto=photo)[0] == post("icone", usuario=ME, icone="verificado")[0] == 200
    before, rows, rows4 = snap(ME), s.rows(ME), s.rows(ME, True)
    id = new(ME); assert re.fullmatch(r"\d{4}-\d\d-\d\d-\d{6}", id)
    assert put(ME, id, "PPSA00001")[0] == 200 and put(ME, id, "CUSA00001", "ps4")[0] == 200, log()
    got = usb()["backups"]; assert len(got) == 1, got
    b = got[0]; assert (b["id"], b["usuario"], b["nome"], b["perfil"]) == (id, ME, 'Ak"ira', True) and b["idade"] < 60
    assert sorted((g["id"], g["ps4"], g["nome"], g["partes"]) for g in b["jogos"]) == [("CUSA00001", True, "Titulo CUSA00001", 2), ("PPSA00001", False, 'Jogo "Um"', 2)] and max(g["kib"] for g in b["jogos"]) > 6000
    assert snap(ME) == before and not (T / "work/saves/lista.db").exists() and not list((U / "VeyraManager" / id).glob("meio"))
    second = new(ME, 0); assert second > id and len(usb()["backups"]) == 1   # (nothing in it yet: not shown)
    assert put(ME, second, "PPSA00001")[0] == 200 and [(x["id"], x["perfil"]) for x in usb()["backups"]] == [(second, False), (id, True)]
    passed("a profile kept on a USB drive")

    # changed since, one save deleted in the console, one new
    f = s.folder(ME, "PPSA00001"); f.joinpath("sdimg_slot1").write_bytes(__import__("saves").image(False, ACC[ME], ME, {"a.dat": b"later"}))
    def forget(title, name, ps4=False):
        import sqlite3
        (s.folder(ME, title, ps4) / f"sdimg_{name}").unlink(); (s.folder(ME, title, ps4) / f"{name}.bin").unlink(missing_ok=True)
        db = sqlite3.connect(s.db(ME, ps4)); db.execute("DELETE FROM savedata WHERE title_id=? AND dir_name=?", (title, name)); db.commit(); db.close()
    forget("PPSA00001", "auto"); face.unlink(); forget("CUSA00001", "SAVE2", True)
    s.add(ME, ACC[ME], "PPSA00001", "newer", {"n": b"stays"})
    after, rows_after, rows4_after = snap(ME), s.rows(ME), s.rows(ME, True)
    got = get(ME, id, "PPSA00001"); assert got[0] == 200, (got, log())
    now = snap(ME); assert all(now[k] == v for k, v in before.items() if "PPSA" in k) and s.read(ME, "PPSA00001", "newer")[0] == {"n": b"stays"} and face.read_bytes() == b"picture"
    line = lambda rs: {x["dir_name"]: {k: v for k, v in x.items() if k != "id"} for x in rs if x["title_id"] == "PPSA00001"}
    assert {k: v for k, v in line(s.rows(ME)).items() if k != "newer"} == line(rows)   # every column as it was
    assert get(ME, id, "CUSA00001", "ps4")[0] == 200 and all(snap(ME)[k] == v for k, v in before.items()) and len(s.rows(ME, True)) == 2
    assert undo(ME, "PPSA00001")[0] == undo(ME, "CUSA00001", "ps4")[0] == 200 and snap(ME) == after and s.rows(ME) == rows_after and s.rows(ME, True) == rows4_after and not face.exists()
    assert not list((T / "work/saves/do-usb").iterdir())
    passed("back to the same profile, as it was; and undone")

    # another user (or this one made again after the console was formatted): theirs, as a copy makes them
    assert "nenhum save de PS5" in why(get(THIRD, id, "PPSA00001")) and "PS4" in why(get(THIRD, id, "CUSA00001", "ps4"))
    (T / f"user/{THIRD:08x}").mkdir(); s.make_db(THIRD); assert get(THIRD, id, "PPSA00001")[0] == 200   # (the console makes the folder with the user)
    assert s.read(THIRD, "PPSA00001", "slot1")[2] == s.read(THIRD, "PPSA00001", "auto")[2] == (ACC[THIRD], THIRD) and s.read(THIRD, "PPSA00001", "auto")[0] == {"a.dat": b"auto" + big}
    assert {(x["dir_name"], x["user_id"], x["account_id"]) for x in s.rows(THIRD)} == {("auto", THIRD, ACC[THIRD]), ("slot1", THIRD, ACC[THIRD])}
    passed("to a new profile, made theirs")

    # ---- the looks ----
    assert post("apagar", foto=photo)[0] == post("icone", usuario=ME, icone="")[0] == post("nome", usuario=ME, nome="Outro")[0] == 200
    code, said = post("backup/perfil", usuario=ME, backup=id); assert code == 200 and "Feche o app" in json.loads(said)["aviso"], said
    u = state()["usuarios"][0]; assert (u["nome"], u["foto"], u["icone"]) == ('Ak"ira', photo, True) and Image.open(io.BytesIO(ask("/api/foto?foto=" + photo)[1])).n_frames == 6
    assert ask("/api/mini?foto=" + photo)[0] == 200 and post("backup/perfil", usuario=ME, backup=second)[0] == 409
    looks = U / "VeyraManager" / id / "perfil.txt"; assert looks.read_text() == f"verificado {photo}\n"
    looks.write_text(f"plus {photo}\n"); assert post("backup/perfil", usuario=ME, backup=id)[0] == 200 and not state()["usuarios"][0]["icone"]   # an older version's
    passed("the photo, the name and the icon come back too")

    # ---- what can go wrong ----
    safe, saferows = snap(ME), s.rows(ME); same = lambda: snap(ME) == safe and s.rows(ME) == saferows
    inside = U / "VeyraManager" / id / "ps5-PPSA00001"; whole = (inside / "sdimg_slot1").read_bytes()
    for bad in (whole[:-1], whole[:70000] + b"!" + whole[70001:], b""):
        (inside / "sdimg_slot1").write_bytes(bad); assert "estragado" in why(get(ME, id, "PPSA00001")) and same(), log()
    (inside / "sdimg_slot1").unlink(); assert "estragado" in why(get(ME, id, "PPSA00001")) and same(); (inside / "sdimg_slot1").write_bytes(whole)
    list_ = (inside / "conteudo.txt").read_bytes()
    for bad in (list_[:-4], list_[:40], b"", list_.replace(b"sdimg_slot1", b"../../../x"), b"\xff" * 600):
        (inside / "conteudo.txt").write_bytes(bad); assert "estragado" in why(get(ME, id, "PPSA00001")) and same(), bad[:50]; usb()
    (inside / "conteudo.txt").write_bytes(list_); assert get(ME, id, "PPSA00001")[0] == 200 and undo(ME, "PPSA00001")[0] == 200 and same()
    (T / "fake/usb-cheio").touch(); third = new(ME, 0); assert "espaço no USB" in why(put(ME, third, "PPSA00001")) and third not in [x["id"] for x in usb()["backups"]]; (T / "fake/usb-cheio").unlink()
    (T / "fake/cheio").touch(); assert "espaço no PS5" in why(get(ME, id, "PPSA00001")) and same(); (T / "fake/cheio").unlink()
    for user, i, title in ((7, id, "PPSA00001"), (ME, "../../x", "PPSA00001"), (ME, "2026-01-01-000000", "PPSA00001"), (ME, id, "../x"), (ME, id, "PPSA99999"), (ME, "", "PPSA00001")):
        assert put(user, i, title)[0] in (404, 409) and get(user, i, title)[0] in (404, 409) and same(), (user, i, title)
    for what in ("backup/novo", "backup/guardar", "backup/restaurar", "backup/perfil"): assert ask(f"/api/{what}?usuario={ME}&backup={id}&jogo=PPSA00001", b"", host=mine)[0] == 403
    assert ask("/api/backups", host=mine)[0] == 404
    U.rename(T / "fake/away"); assert "USB" in why(get(ME, id, "PPSA00001")) and "USB" in why(put(ME, id, "PPSA00001")) and "USB" in why(post("backup/perfil", usuario=ME, backup=id)) and same()
    passed("a damaged, full or missing drive changes nothing")
    one.terminate()
    raise SystemExit(0)
if part == "escolhas":
    a, b = (json.loads(ask("/api/foto", saved(gif, k, duration=80))[1])["id"] for k in ("GIF", "PNG"))

    assert ask(f"/api/usar?usuario={ME}&foto={a}", b"")[0] == 200 and ask(f"/api/usar?usuario={OTHER}&foto={b}", b"")[0] == 200
    sent = m.beat()
    assert sorted(sent[1:].split("\n")[:-1]) == sorted([f"{ME} {T}/work/fotos/{a}.png", f"{OTHER} {T}/work/fotos/{b}.png"]), sent
    assert [u["foto"] for u in state()["usuarios"]] == [a, b, ""]
    assert ask(f"/api/usar?usuario=7&foto={a}", b"")[0] == 404 and ask(f"/api/usar?usuario={ME}&foto=../../x", b"")[0] == 404
    assert ask(f"/api/usar?usuario={ME}&foto=00000000", b"")[0] == 404 and ask("/api/foto?foto=../log")[0] == 404
    assert ask(f"/api/usar?usuario={ME}&foto=", b"", {})[0] == 403 and ask(f"/api/usar?usuario={ME}&foto={a}")[0] == 404
    mine = socket.gethostbyname(socket.gethostname())
    assert not mine.startswith("127.")
    assert ask("/api/estado", host=mine)[0] == 200 and ask("/api/foto", saved(gif, "GIF"), host=mine)[0] == 200
    for path in (f"/api/usar?usuario={ME}&foto=", f"/api/apagar?foto={a}", "/api/sair"): assert ask(path, b"", host=mine)[0] == 403
    passed("one picture per profile; the phone can only send")

    assert ask(f"/api/apagar?foto={b}", b"")[0] == 200 and [u["foto"] for u in state()["usuarios"]] == [a, "", ""]
    assert ask(f"/api/usar?usuario={ME}&foto=", b"")[0] == 200 and m.beat() == "U"
    assert ask(f"/api/usar?usuario={ME}&foto={a}", b"")[0] == 200
    passed("removed, and back to the original")

    # ---- the icon after the name ----
    icon = lambda user, which: ask(f"/api/icone?usuario={user}&icone={which}", b"")
    shown = lambda: [u["icone"] for u in state()["usuarios"]]
    assert shown() == [False, False, False]
    code, said = icon(ME, "verificado")
    assert code == 200 and "Feche o app" in json.loads(said)["aviso"] and shown() == [True, False, False]
    ON = {"firstName": 'Ak"ira', "lastName": "", "isOfficiallyVerified": "true"}   # just what teste-avatar wrote, seen to work on 14.23
    assert json.loads(ONLINE.read_text()) == ON
    assert (T / f"work/originais/online-{ME}.json").read_text() == BEFORE
    until("the home screen restarts for the icon, once", lambda: (m.beat(), events())[1][-2:] == ["encerrou 100", "entrou 101"])
    m = Module(); until("on", lambda: m.beat() is not None and state()["estado"] == 1)
    assert m.beat() == f"U{ME} {T}/work/fotos/{a}.png\n"
    code, said = icon(ME, "verificado"); assert code == 200 and "Feche" not in json.loads(said)["aviso"]   # (it was already)
    time.sleep(4); m.beat(); assert events()[-1] == "entrou 101"
    (T / "fake/tema").touch()
    code, said = icon(ME, ""); assert code == 200 and "Reinicie" in json.loads(said)["aviso"] and shown() == [False, False, False]
    folder = T / f"faces/0x{OTHER:08x}"; theirs = folder / "online.json"; kept = T / f"work/originais/online-{OTHER}.json"   # one the console made no file for
    assert icon(OTHER, "verificado")[0] == 500 and icon(OTHER, "")[0] == 200 and not folder.exists()
    folder.mkdir(); assert icon(OTHER, "")[0] == 200 and not theirs.exists()
    for _ in range(2): assert icon(OTHER, "verificado")[0] == 200 and json.loads(theirs.read_text()) == {**ON, "firstName": "Luna"} and shown() == [False, True, False]
    assert theirs.stat().st_mode & 0o777 == 0o644 and icon(OTHER, "")[0] == 200 and not theirs.exists() and not kept.exists()
    assert icon(OTHER, "verificado")[0] == 200; theirs.write_text(BEFORE); assert icon(OTHER, "verificado")[0] == 200 and kept.read_text() == BEFORE   # the console made it since
    assert icon(OTHER, "")[0] == 200 and json.loads(theirs.read_text()) == {**json.loads(BEFORE), "isOfficiallyVerified": "false"}
    shutil.rmtree(folder); kept.unlink()
    time.sleep(4); m.beat(); assert events()[-1] == "entrou 101"
    (T / "fake/tema").unlink()
    assert json.loads(ONLINE.read_text()) == {**json.loads(BEFORE), "isOfficiallyVerified": "false"}
    assert icon(7, "verificado")[0] == 404 and icon(ME, "coroa")[0] == icon(ME, "plus")[0] == 400
    for text in ("{}", '{ "a" : 1 }', '{"isOfficiallyVerified" : "false" , "a":[1]}', '{"a":1,"isOfficiallyVerified":null}'):
        ONLINE.write_text(text)
        assert icon(ME, "verificado")[0] == 200 and json.loads(ONLINE.read_text()) == ON, text
    ONLINE.write_text("not json"); assert icon(ME, "verificado")[0] == 500 and ONLINE.read_text() == "not json"
    ONLINE.unlink(); assert icon(ME, "verificado")[0] == 200 and shown() == [True, False, False]
    assert (T / f"work/originais/online-{ME}.json").read_text() == BEFORE
    until("restarted again", lambda: (m.beat(), events())[1][-2:] == ["encerrou 101", "entrou 102"])
    m = Module(); until("on", lambda: m.beat() is not None and state()["estado"] == 1)
    passed("the icon after the name: on, off, and the console's own file back")

    stamp = (T / "data/veyra-manager/app/PPSA97243/eboot.bin").stat().st_mtime_ns
    two = start()
    until("the first copy ends", lambda: one.poll() == 0)
    until("the second takes over", lambda: m.beat() == f"U{ME} {T}/work/fotos/{a}.png\n" and state()["estado"] == 1)
    assert events()[-1] == "entrou 102" and (T / "data/veyra-manager/app/PPSA97243/eboot.bin").stat().st_mtime_ns == stamp
    assert "instalado!" not in log() and "atualizado" not in log()
    passed("sent again: the choice is kept, the home screen left alone")
    until("the system's log is kept", lambda: (T / "work/console.txt").read_text() == "por que nao abriu\n")
    assert (T / "work/log-anterior.txt").exists()
    passed("what the system says is kept, and the log of the time before")
    (T / "fake/sem-icone").touch(); (T / "work/app-instalado.txt").write_text("another")
    ONLINE.write_text(BEFORE)   # the console wrote its own again
    folder.mkdir(); theirs.write_text('{"isOfficiallyVerified":"true"}'); (T / f"work/originais/icone-{OTHER}").write_text("1")   # left by an older version, with its mark
    tool = T / f"faces/0x{THIRD:08x}"; tool.mkdir(); (tool / "picture128.dds").touch(); (tool / "online.json").write_text(json.dumps(ON, separators=(",", ":")))   # by an app that changes avatars
    three = start()
    until("an icon refused is said", lambda: "não consegui pôr o ícone em Mídia (0x80990001)" in log() and state()["usuarios"])
    assert json.loads(ONLINE.read_text()) == ON and "posto de novo" in log() and shown() == [True, False, False], log()
    assert not theirs.exists() and json.loads((tool / "online.json").read_text()) == {**ON, "isOfficiallyVerified": "false"} and log().count(", tirado") == 2
    passed("nobody has the icon but who chose it")
    passed("the icon refused by the system: said, and the rest works")
    (T / "work/icone.txt").write_text("plus"); (T / "work/plus.png").touch(); (T / f"work/originais/verificado-{ME}").rename(T / f"work/originais/icone-{ME}")   # chosen in a version that had it
    four = start(); until("the one after", lambda: three.poll() == 0 and state()["usuarios"] and "instalando" not in log())
    assert shown() == [False, False, False] and not (T / "work/icone.txt").exists() and not (T / "work/plus.png").exists() and not list((T / "work/originais").glob("icone-*")) and json.loads(ONLINE.read_text())["isOfficiallyVerified"] == "false"
    passed("the PS Plus icon of older versions goes away")

    four.terminate(); two.terminate()
    raise SystemExit(0)

if part == "trofeus":
    import threading
    sys.path.insert(0, "/tests"); from modulo_falso import Fake, NAMES, KINDS, pictures, png
    fake, going = Fake(), True
    def beats():
        while going: fake.beat(); time.sleep(.1)
    threading.Thread(target=beats, daemon=True).start()
    until("on", lambda: state()["estado"] == 1)
    get = lambda path, body=None: (lambda r: (r[0], json.loads(r[1])))(ask("/api/trofeus" + path, body))
    code, said = get(f"?usuario={ME}")
    assert code == 200 and [s["nome"] for s in said["conjuntos"]] == list(fake.sets.values()) and fake.jobs == [f"L {ME} 0 - 0"], (said, fake.jobs)
    one = f"?usuario={ME}&conjunto=NPWR11111_00&tipo=ps5"
    code, said = get("/lista" + one)
    assert code == 200 and [t["tem"] for t in said["trofeus"]].count(True) == 2 and said["trofeus"][1]["oculto"] and said["trofeus"][1]["nome"] == NAMES[1][1]
    assert get("/liberar" + one + "&trofeu=1", b"")[0] == 200 and fake.jobs[-1] == f"D {ME} 1 NPWR11111_00 1"
    assert [t["id"] for t in get("/lista" + one)[1]["trofeus"] if t["tem"]] == [1, 3, 4]   # only that one more
    assert get("/liberar" + one.replace("ps5", "ps4") + "&trofeu=0", b"") == (409, {"erro": "O PS5 não abriu os troféus desse jogo. (0x80551600)"})
    assert get("/liberar" + one + "&trofeu=-1", b"")[0] == 200 and all(t["tem"] for t in get("/lista" + one)[1]["trofeus"])
    for n in (0, -1):
        code, picture = ask(f"/api/trofeus/icone{one}&trofeu={n}"); assert code == 200 and Image.open(io.BytesIO(picture)).size == (64, 64) and fake.jobs[-1] == f"I {ME} 1 NPWR11111_00 {n}"
    assert ask(f"/api/trofeus/icone{one}&trofeu=5")[0] == 404 and ask(f"/api/trofeus/icone{one}")[0] == 404 and ask(f"/api/trofeus/icone{one}&trofeu=-2")[0] == 400
    # The console's own pictures of the four kinds: the larger, and nothing from a file that is not whole.
    rco, big = T / "fake/figuras.rco", [png((k, 9, 9), 65 + k) for k in range(4)]
    kind = lambda n: ask(f"/api/trofeus/tipo?trofeu={n}")
    assert kind(1)[0] == 404
    whole = pictures([("iconid_trophy", [png((1, 1, 1))]), *((n, [png((9, 9, 9), 33), p]) for n, p in zip(KINDS, big)), ("iconid_x", [b"<svg/>" * 99])]); rco.write_bytes(whole)
    assert [kind(n) for n in (1, 2, 3, 4)] == [(200, p) for p in big] and [kind(n)[0] for n in (0, 5, -1, "")] == [404] * 4
    for size in (0, 40, 0x50, 200, 700, len(whole) // 2): rco.write_bytes(whole[:size]); assert kind(4)[0] == 404, size
    for at in range(0, 0x50 + 28 * 6 + 16 * 17, 4):   # any number wrong: an answer all the same (and no reading outside, which the build checks)
        for wrong in (0, 0xffffffff, 0x7ffffff0, 0x1000): rco.write_bytes(whole[:at] + struct.pack("<I", wrong) + whole[at + 4:]); assert kind(3)[0] in (200, 404), (at, wrong)
    rco.write_bytes(pictures([(KINDS[0], [b"<svg/>" * 99])])); assert kind(1)[0] == 404
    passed("the console's pictures of the four kinds of trophies")
    asked = len(fake.jobs)
    for bad in (one, one.replace("_00", "_0x") + "&trofeu=1", one.replace("NPWR", "../.") + "&trofeu=1", one + "&trofeu=-2", one + "&trofeu=9999", one.replace(str(ME), "77") + "&trofeu=1"):
        assert get("/liberar" + bad, b"")[0] in (400, 404), bad
    assert ask("/api/trofeus/liberar" + one + "&trofeu=1", b"", {})[0] == 403 and len(fake.jobs) == asked
    assert ask("/api/modulo?pedido=1", b'{"x":1}')[0] == 200   # one nobody waits for
    # The home screen goes away in the middle: said, not waited for forever, and works again after.
    fake.quiet = True
    threading.Timer(1, lambda: screen(777)).start()
    begin = time.time(); code, said = get(f"?usuario={ME}")
    assert code == 503 and time.time() - begin < 20 and fake.jobs[asked:] == [f"L {ME} 0 - 0"] * 3, (code, said, fake.jobs[asked:])
    fake.quiet = False
    until("on again", lambda: state()["estado"] == 1)
    assert get(f"?usuario={ME}")[0] == 200
    passed("trophies: listed, one unlocked, all unlocked, what is wrong refused")
    going = False; two.terminate()
    raise SystemExit(0)

time.sleep(3.5); m.beat(); time.sleep(.6)
screen(200)
until("back in after a restart", lambda: events()[-1] == "entrou 200")
m = Module()
until("on again", lambda: m.beat() is not None and state()["estado"] == 1)
passed("the home screen restarted: back in by itself")

time.sleep(3.5); m.beat(); time.sleep(.6)
(T / "fake/app").touch(); screen(300)
until("waits for the app to close", lambda: "Feche" in state()["texto"])
time.sleep(4); assert events()[-1] == "entrou 200"
(T / "fake/app-nosso").touch(); (T / "fake/app").unlink()   # ours isn't a game, but counts
time.sleep(2); assert events()[-1] == "entrou 200" and "Feche" in state()["texto"]
(T / "fake/app-nosso").unlink()
until("in once it is closed", lambda: events()[-1] == "entrou 300")
passed("not while a game or app is open")

two.terminate(); two.wait(); two = start()   # a newer version, sent over one that is running
until("it answers", lambda: state()["usuarios"])
m = Module("V0")
until("an old module is replaced", lambda: (m.beat(), events())[1][-2:] == ["encerrou 300", "entrou 301"])
warned("modulo antigo")
m = Module(); until("on", lambda: m.beat() is not None and state()["estado"] == 1)
passed("an update restarts the home screen once")

time.sleep(3.5); m.beat(); time.sleep(.6)
screen(400); until("in", lambda: events()[-1] == "entrou 400")
until("let go of again", lambda: events()[-1] == "soltou 400", 12)
until("a frozen home screen is ended", lambda: "encerrou 400" in events(), 40)
until("tried once more", lambda: events()[-1] == "entrou 401")
screen(500)
until("then left alone", lambda: state()["estado"] == 2)
time.sleep(4); assert events()[-1] == "entrou 401"
passed("a home screen that freezes or restarts twice is left alone")
two.terminate(); two.wait()
print("PASS all")
