"""Lists the models of clothes and armor that upstream's converter leaves out (extras.sh converts them).

usage: worn.py SKYRIM_DATA CONVERTED_DATA > list

It converts what somebody in the game wears from the start, so a helmet or a mask that is only ever found stays invisible, and the
head under it with it. Read are the records of armor in Skyrim.esm and the tables of contents of the converted archives."""
import glob
import os
import struct
import sys
import zlib


def records(esm, types):
    d = open(esm, "rb").read()
    i = 24 + struct.unpack_from("<I", d, 4)[0]
    while i < len(d):
        size = struct.unpack_from("<I", d, i + 4)[0]
        if d[i + 8:i + 12].decode("latin1") in types:
            j = i + 24
            while j < i + size:
                t, s, flags, form = struct.unpack_from("<4sIII", d, j)
                if t == b"GRUP":
                    j += 24
                    continue
                b = d[j + 24:j + 24 + s]
                if flags & 0x40000:
                    b = zlib.decompress(b[4:])
                subs, k, big = [], 0, 0
                while k + 6 <= len(b):
                    st, sz = struct.unpack_from("<4sH", b, k)
                    k += 6
                    if st == b"XXXX":
                        big = struct.unpack_from("<I", b, k)[0]
                        k += sz
                        continue
                    if big:
                        sz, big = big, 0
                    subs.append((st.decode(), b[k:k + sz]))
                    k += sz
                yield t.decode(), form, flags, subs
                j += 24 + s
        i += size


def key(path):  # upstream's name of an asset: FNV-1a of its path
    h = 0xcbf29ce484222325
    for c in path.encode("latin1"):
        h = ((h ^ c) * 0x100000001b3) & 0xffffffffffffffff
    return h & 0x7fffffffffffffff


def heavy(path):  # the engine asks for the heavier one of a body's two shapes
    p = path.lower().replace("\\", "/")
    p = p if p.startswith("meshes/") else "meshes/" + p
    return p[:-5] + "1.nif" if p[-6:-4] in ("_0", "_1") else p


def main():
    skyrim, data = sys.argv[1:3]
    have = set()
    for name in glob.glob(os.path.join(data, "*.osk")):
        with open(name, "rb") as f:
            h = f.read(64)
            if h[:4] != b"OSKP":
                continue
            n, toc = struct.unpack_from("<I", h, 8)[0], struct.unpack_from("<Q", h, 16)[0]
            f.seek(toc)
            t = f.read(32 * n)
            have.update(struct.unpack_from("<Q", t, 32 * i)[0] for i in range(n))
    models, worn = {}, []
    for t, form, flags, subs in records(os.path.join(skyrim, "Skyrim.esm"), ("ARMA", "ARMO")):
        if t == "ARMA":
            models[form] = [b[:-1].decode("latin1") for s, b in subs if s in ("MOD2", "MOD3")]
        elif any(s == "FULL" for s, b in subs) and not any(s == "TNAM" for s, b in subs):  # has a name, is no variant of another
            parts = next((b for s, b in subs if s in ("BODT", "BOD2")), b"\0" * 4)
            worn.append(([struct.unpack("<I", b)[0] for s, b in subs if s == "MODL"], struct.unpack_from("<I", parts)[0]))
    missing = set()
    for addons, parts in worn:
        for a in addons:
            for m in models.get(a, []):
                p = heavy(m)
                i = p.rfind("/") + 1
                for q in [p] + ([p[:i] + "1stperson" + p[i:]] if parts & 0x1c else []):  # the player's own arms, seen from his eyes
                    if key(q) not in have:
                        missing.add(q)
    print("\n".join(sorted(missing)))


if __name__ == "__main__":
    main()