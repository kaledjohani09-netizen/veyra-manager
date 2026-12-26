"""The home screen's module, made up: beats, and answers about trophies as trofeus.h does. For test.py and, run by itself, host/shots.cpp."""
import json, socket, struct, time, urllib.request, zlib

def png(colour, side=64):
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    lines = b"".join(b"\0" + b"".join(bytes(colour if (x - 32) ** 2 + (y - 32) ** 2 < 500 else (30, 34, 48)) for x in range(side)) for y in range(side))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">2I5B", side, side, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(lines)) + part(b"IEND", b"")

def pictures(files):
    """The home screen's file of pictures, as the console's: [(name, [a PNG for each size])]"""
    words, names, data, tree = b"", b"", b"", b""
    def word(text):
        nonlocal words
        words += text + b"\0"; return len(words) - len(text) - 1
    for name, sizes in files:
        at = len(names); names += struct.pack("<I", len(tree)) + name.encode() + b"\0" * (4 - len(name) % 4)
        tree += struct.pack("<2I5i", word(b"texture"), 1 + len(sizes), 0, -1, -1, -1, -1) + struct.pack("<4I", word(b"id"), 9, at, 0)
        for one in sizes: tree += struct.pack("<4I", word(b"src"), 8, len(data), len(one)); data += one + bytes(-len(one) % 16)
    head, at = [0x464f4352, 0x110], 0x50
    for table in (tree, names, b"", words, b"", b"", b"", b"", data): head += [at, len(table)]; at += len(table) + -len(table) % 4
    return struct.pack("<20I", *head) + b"".join(t + bytes(-len(t) % 4) for t in (tree, names, words, data))

KINDS = ("iconid_trophy_grade1_platinum", "iconid_trophy_grade2_gold", "iconid_trophy_grade3_silver", "iconid_trophy_grade4_bronze")

NAMES = [(1, "Lenda do Vale", "Conquiste todos os outros troféus", False), (2, "Sem arranhões", "Vença o chefe final sem levar dano", True), (3, "Colecionador", "Encontre as 50 relíquias", False)]
NAMES += [(4, f"Capítulo {k}", f"Termine o capítulo {k}", False) for k in range(1, 9)]

class Fake:
    def __init__(self):
        self.sets = {("NPWR11111_00", 1): "Aventura no Vale", ("NPWR22222_00", 1): "Corrida Total 5", ("NPWR33333_01", 0): "Reino Perdido"}
        self.has = {k: {3, 4} for k in self.sets}
        self.jobs, self.quiet = [], False
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); self.s.settimeout(1); self.s.connect(("127.0.0.1", 9062)); self.t = 0
    def answer(self, text):
        op, user, ps5, which, trophy = text.split()
        key, trophy = (which, int(ps5)), int(trophy)
        if op == "L": return {"conjuntos": [{"id": i, "ps5": bool(p), "nome": n, "tem": len(self.has[i, p]), "total": len(NAMES)} for (i, p), n in self.sets.items()]}
        if key not in self.sets: return {"erro": "O PS5 não abriu os troféus desse jogo. (0x80551600)"}
        if op == "I": return png((60, 160, 230) if trophy < 0 else (40 + trophy * 18, 200 - trophy * 14, 120)) if trophy != 5 else {"erro": "Sem ícone. (0x00000000)"}
        if op == "R": return {"trofeus": [{"id": n, "grau": g, "nome": a, "texto": b, "oculto": h, "tem": n in self.has[key]} for n, (g, a, b, h) in enumerate(NAMES)]}
        self.has[key] |= set(range(len(NAMES))) if trophy < 0 else {trophy}
        return {}
    def beat(self):
        self.t += 1
        try:
            self.s.send(f"TV1 {self.t}".encode()); got = self.s.recv(4096).decode()
        except OSError: return None
        if got[0] == "J":
            id, text = got[1:].split(" ", 1)
            self.jobs.append(text)
            if not self.quiet:
                r = urllib.request.Request(f"http://127.0.0.1:8097/api/modulo?pedido={id}", (lambda a: a if isinstance(a, bytes) else json.dumps(a).encode())(self.answer(text)), {"X-Veyra": "1"})
                urllib.request.urlopen(r, timeout=5).read()
        return got

if __name__ == "__main__":
    m = Fake()
    while True: m.beat(); time.sleep(.1)
