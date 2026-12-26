"""Made-up saves for the made-up console: see saves_pc.h for what an image is here. SPDX-License-Identifier: GPL-3.0-or-later"""
import io, sqlite3, struct, tarfile
T_COLUMNS = ("id INTEGER PRIMARY KEY, title_id TEXT, dir_name TEXT, main_title TEXT, sub_title TEXT, detail TEXT, is_broken INTEGER, "
             "size_kib INTEGER, mtime TEXT, account_id INTEGER, user_id INTEGER, faked_owner INTEGER, cloud_icon_url TEXT, cloud_revision INTEGER, new_thing TEXT")

def sfo(account, user, own_user=False):
    values = {"ACCOUNT_ID": struct.pack("<Q", account), "MAINTITLE": b"x\0", **({"USER_ID": struct.pack("<I", user)} if own_user else
              {"PARAMS": struct.pack("<II", 7, user) + b"p" * 1016})}
    keys = data = entries = b""
    for k, v in values.items():
        entries += struct.pack("<HHIII", len(keys), 4, len(v), len(v), len(data)); keys += k.encode() + b"\0"; data += v
    keys += b"\0" * (-len(keys) % 4)
    start = 20 + len(entries)
    return b"\0PSF" + struct.pack("<IIII", 0x101, start, start + len(keys), len(values)) + entries + keys + data

def image(ps4, account, user, files, block=False):
    s = sfo(account, user, own_user=block)
    head = bytearray(0x8000); head[0], head[1] = 1 if ps4 else 2, block
    if block: head[0x1000:0x1000 + 20 + len(s)] = b"PS5PARAM" + struct.pack("<III", 0, len(s), 20) + s
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w") as t:
        for name, data in {"sce_sys/param.sfo": b"\0" * len(s) if block else s, "sce_sys/keystone": b"key of %d" % user, **files}.items():
            for i in range(1, name.count("/") + 1):
                d = tarfile.TarInfo("/".join(name.split("/")[:i])); d.type, d.mode = tarfile.DIRTYPE, 0o755; t.addfile(d)
            e = tarfile.TarInfo(name); e.size = len(data); t.addfile(e, io.BytesIO(data))
    return bytes(head) + out.getvalue()

def inside(raw):
    """(the game's files, the whole sce_sys, (account, user) of whichever param.sfo counts)"""
    s = None
    files, own = {}, {}
    with tarfile.open(fileobj=io.BytesIO(raw[0x8000:])) as t:
        for m in t:
            if m.isfile(): name = m.name.removeprefix("./"); (own if name.startswith("sce_sys/") else files)[name] = t.extractfile(m).read()
    s = raw[0x1000 + 20:] if raw[1] else own["sce_sys/param.sfo"]
    keys, values, count = struct.unpack("<III", s[8:20]); found = {}
    for i in range(count):
        k, _, n, _, at = struct.unpack("<HHIII", s[20 + 16 * i:36 + 16 * i]); found[s[keys + k:s.index(b"\0", keys + k)].decode()] = s[values + at:values + at + n]
    user = found.get("USER_ID") or found["PARAMS"][4:8]
    return files, own, (struct.unpack("<Q", found["ACCOUNT_ID"])[0], struct.unpack("<I", user)[0])

class Saves:
    def __init__(self, t):
        self.t = t
        for d in ("user", "listas", "capas"): (t / d).mkdir(exist_ok=True)
        with sqlite3.connect(t / "app.db") as db: db.execute("CREATE TABLE tbl_contentinfo (titleId TEXT, titleName TEXT)")
        db.close()
    def game(self, title, name):
        with sqlite3.connect(self.t / "app.db") as db: db.execute("INSERT INTO tbl_contentinfo VALUES (?,?)", (title, name))
        db.close()
    def folder(self, user, title, ps4=False): return self.t / f"user/{user:08x}" / ("savedata" if ps4 else "savedata_prospero") / title
    def db(self, user, ps4=False): return self.t / "listas" / ("savedata" if ps4 else "savedata_prospero") / f"{user:08x}/db/user/savedata.db"
    def make_db(self, user, ps4=False):
        p = self.db(user, ps4)
        if p.exists(): return
        p.parent.mkdir(parents=True)
        db = sqlite3.connect(p); db.execute(f"CREATE TABLE savedata ({T_COLUMNS})"); db.commit(); db.close()
    def rows(self, user, ps4=False):
        db = sqlite3.connect(self.db(user, ps4)); db.row_factory = sqlite3.Row
        out = [dict(x) for x in db.execute("SELECT * FROM savedata ORDER BY title_id, dir_name")]; db.close(); return out
    def add(self, user, account, title, name, files, ps4=False, block=False, sub="", size=0):   # size: an image is as big as the game made it, however little is in it
        f = self.folder(user, title, ps4); f.mkdir(parents=True, exist_ok=True); self.make_db(user, ps4)
        (f / f"sdimg_{name}").write_bytes(image(ps4, account, user, files, block).ljust(size, b"\0"))
        if ps4: (f / f"{name}.bin").write_bytes(b"chave" + b"\0" * 91)
        db = sqlite3.connect(self.db(user, ps4))
        db.execute("INSERT INTO savedata (title_id, dir_name, main_title, sub_title, detail, is_broken, size_kib, mtime, account_id, user_id, faked_owner, cloud_icon_url, cloud_revision, new_thing) "
                   "VALUES (?,?,?,?,?,0,1,?,?,?,1,'http://x',9,'n')", (title, name, "Titulo " + title, sub, "d", "2026-12-0" + str(len(name) % 9 + 1), account, user)); db.commit(); db.close()
    def read(self, user, title, name, ps4=False): return inside((self.folder(user, title, ps4) / f"sdimg_{name}").read_bytes())
