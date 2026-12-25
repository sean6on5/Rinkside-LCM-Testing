"""PS3 play-by-play commentary -> Xbox 360 (documentation/game/legacy-classic.md, "Announcers").

    python tools/content/commentary_ps3_to_x360.py <ps3 audio folder> <new audio folder> [--check <stock x360 audio folder>]

Each audio folder has speech/ and context/ in it. The sound streams (.sbs), the sample index (.sbr), the scripts and the
acme data are the same on both consoles: copied as they are. The index files differ: a platform tag (PS30 / X360), and
the blank runtime space in each event record is bigger on PS3.
--check converts the stock PS3 set and compares it with the stock Xbox 360 one. samples.sbr and speechmoduledef.xml
differ there in their content, not their format, and do not count.
"""
import bisect
import os
import shutil
import struct
import sys

TAG = {"graffitidata.bin": "GRF0", "sentencedata.bin": "SPC0", "keywords.bin": "KWD0", "repetitionpools.bin": "REP0"}
EVENTS = ("speecheventsubscr.bin", "contexteventsubscr.bin", "acmevents.bin")
CONTENT_ONLY = ("samples.sbr", "speechmoduledef.xml")


def u32(d, o):
    return struct.unpack_from(">I", d, o)[0]


def need(ok, what):
    if not ok:
        sys.exit("error: " + what)


def read(*path):
    with open(os.path.join(*path), "rb") as f:
        return f.read()


def retag(d, magic):
    need(d[:8] == magic.encode() + b"PS30", f"not a PS3 {magic} table")
    return d[:4] + b"X360" + d[8:]


def cut(d, holes):
    """d without the zero bytes at holes [(offset, length)], and the function old offset -> new offset."""
    holes = sorted(holes)
    at = [h[0] for h in holes]
    total = [0]
    out = bytearray()
    last = 0
    for o, n in holes:
        need(o >= last and not any(d[o:o + n]), f"blank space at {o:#x} is not blank")
        out += d[last:o]
        last = o + n
        total.append(total[-1] + n)
    out += d[last:]
    return out, lambda x: x - total[bisect.bisect_right(at, x)]


def csi(d):
    """MOIR event names: header 64 -> 40 bytes, records of 24 -> 12, name offsets."""
    need(d[:4] == b"MOIR" and d[8] == 7, "not a PS3 event name table")
    n = struct.unpack_from(">H", d, 10)[0]
    strings = 0x40 + 24 * n
    shift = 24 + 12 * n
    need(not any(d[0x14:0x40]), "event name table: header is not blank")
    out = bytearray(d[:8] + b"\x05" + d[9:0x28])
    for i in range(n):
        r = d[0x40 + 24 * i:0x58 + 24 * i]
        need(not any(r[:12]) and not any(r[20:]) and u32(r, 12) >= strings, f"event name {i}: unknown record")
        out += bytes(4) + struct.pack(">I", u32(r, 12) - shift) + r[16:20]
    out += d[strings:].rstrip(b"\0") + b"\0"
    return bytes(out) + bytes(-len(out) % 16)


def events(d):
    """EVT0: 24 blank bytes less in every event; every offset in the tables."""
    d = retag(d, "EVT0")
    n, m, t_ev, t_par = struct.unpack_from(">4I", d, 0x14)
    out, new = cut(d, [(u32(d, t_ev + 4 * i) + 24, 24) for i in range(n)])
    where = [0x1C, 0x20] + [t_ev + 4 * i for i in range(n)] + [t_par + 4 * i for i in range(m)]
    for i in range(m):
        o = u32(d, t_par + 4 * i)
        count, tab = u32(d, o + 8), u32(d, o + 16)
        if count:
            where += [o + 16] + [tab + 4 * k for k in range(count)]
    for w in set(where):
        struct.pack_into(">I", out, new(w), new(u32(d, w)))
    return bytes(out)


def contexts(d, uids):
    """CTX0: 8 blank bytes less after every event a context answers to or raises; every offset.

    Offsets are found by value: 4-aligned words that point into the record area. That is exact on the stock file. A
    context's packed word (+8) can look like one."""
    d = retag(d, "CTX0")
    words, tail = u32(d, 0x28), 0x2C
    count = u32(d, 0x10)
    table = next((o for o in range(0x30, words, 4) if not u32(d, o) and u32(d, o + 4) == o + 8 * count), None)
    need(table is not None, "contexts: no context table")
    first = u32(d, table + 4)
    holes = []
    o = first
    while o < words:
        if u32(d, o) >> 16 in uids:
            z = 1
            while o + 4 * z < words and not u32(d, o + 4 * z):
                z += 1
            need(z > 4, f"contexts: event at {o:#x} without blank space")
            holes.append((o + 4, 8))
            o += 4 * z
        else:
            o += 4
    out, new = cut(d, holes)
    records = [u32(d, table + 8 * i + 4) for i in range(count)]
    packed = {r + 8 for r in records}
    for w in [0x28, tail] + list(range(0x30, words, 4)):
        v = u32(d, w)
        if w in packed or not first <= v < len(d) or (v & 3 and w != tail):
            continue
        struct.pack_into(">I", out, new(w), new(v))
    # Every context still has its own name.
    for i, was in enumerate(records):
        a, name = u32(d, was + 56), u32(out, u32(out, table + 8 * i + 4) + 56)
        need(d[a:d.index(b"\0", a)] == out[name:out.index(b"\0", name)], f"contexts: record {i} changed its name")
    print(f"  contexts: {count} contexts, {len(holes)} events")
    return bytes(out)


def convert(name, d, uids):
    if name in TAG:
        return retag(d, TAG[name])
    if name.endswith(".csi"):
        return csi(d)
    if name in EVENTS:
        return events(d)
    if name == "contexts.bin":
        return contexts(d, uids)
    return d


def main():
    args = sys.argv[1:]
    if len(args) not in (2, 4) or (len(args) == 4 and args[2] != "--check"):
        sys.exit(__doc__)
    src, dst = args[:2]
    stock = args[3] if len(args) == 4 else None
    need(not os.path.exists(dst), f"{dst} exists")
    files = [f"{k}/{f}" for k in ("speech", "context") for f in sorted(os.listdir(os.path.join(src, k)))
             if f.startswith("pbp_eng_")]
    uids = {struct.unpack_from(">H", read(src, f), 16)[0] for f in files if f.endswith(".csi")}
    for k in ("speech", "context"):
        os.makedirs(os.path.join(dst, k))
    bad = 0
    for f in files:
        name = f.split("pbp_eng_")[1]
        if name == "samples.sbs":
            if not stock:
                shutil.copyfile(os.path.join(src, f), os.path.join(dst, f))
            continue
        d = convert(name, read(src, f), uids)
        with open(os.path.join(dst, f), "wb") as out:
            out.write(d)
        if stock:
            same = read(stock, f) == d
            bad += not same and name not in CONTENT_ONLY
            print(f"  {'same' if same else 'other content' if name in CONTENT_ONLY else 'DIFFERENT'}: {f}")
    print(f"done: {dst}" + (f", {bad} file(s) not as the stock ones" if stock else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
