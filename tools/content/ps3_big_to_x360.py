"""Convert PS3 NHL Legacy menu / overlay .big files (Apt movies) to Xbox 360.

  python3 ps3_big_to_x360.py <in: file or folder> <out: file or folder> [--stock folder]

Both consoles use the same archive, movie, script and shape data (all big-endian). Only the pictures differ:
PS3 has DDS, the 360 has XPR2: a Direct3D header and the texels, tiled and byte-swapped. Texels are moved, never
re-encoded, so nothing is lost (pictures of 16 px or less a side grow to 32, see widened). Handles BGRA32, DXT1, DXT3 and
DXT5 without mip levels and stops on anything else.
Checked Dec 24 on stock overlay_0/2/24/34, stdticker and nhlmainmenubackground: scripts, constants and shapes are the
same on both consoles, and all 136 PS3 pictures convert to the stock 360 ones byte for byte.
--stock: a stock export (the folder holding fe/). Its files' 16-byte end tag (the same on both consoles) is put back;
mods leave it off. Other file types in a folder are copied.
Each output is read back and compared texel by texel. Needs numpy.
"""
import argparse, pathlib, shutil, struct
import numpy as np

FMT = {b'DXT1': (0x12, 4, 8), b'DXT3': (0x13, 4, 16), b'DXT5': (0x14, 4, 16)}   # GPU format, block side, bytes


def unrefpack(d):
    fl = d[0]; p = 2; n = 4 if fl & 0x80 else 3
    if fl & 1: p += n
    size = int.from_bytes(d[p:p + n], 'big'); p += n; o = bytearray()
    while True:
        a = d[p]; p += 1; c = 0
        if a < 0x80:
            b = d[p]; p += 1; l = a & 3; c = ((a >> 2) & 7) + 3; f = ((a & 0x60) << 3) + b + 1
        elif a < 0xC0:
            b, e = d[p:p + 2]; p += 2; l = b >> 6; c = (a & 63) + 4; f = ((b & 63) << 8) + e + 1
        elif a < 0xE0:
            b, e, g = d[p:p + 3]; p += 3; l = a & 3; c = ((a & 12) << 6) + g + 5; f = ((a & 16) << 12) + (b << 8) + e + 1
        elif a < 0xFC: l = ((a & 31) << 2) + 4
        else: l = a & 3
        o += d[p:p + l]; p += l
        if c:
            s = len(o) - f
            if s < 0: raise ValueError('bad RefPack offset')
            if f >= c: o += o[s:s + c]
            else: o += (bytes(o[s:]) * (c // f + 1))[:c]
        if a >= 0xFC: break
    if len(o) != size: raise ValueError('bad RefPack length')
    return bytes(o)


def refpack(d):
    """EA LZ77 with a short hash chain."""
    n = len(d); out = bytearray(b'\x10\xfb' + n.to_bytes(3, 'big')); heads = {}; prev = [-1] * n; lit = i = 0
    if n >= 1 << 24: raise ValueError('too large for RefPack')
    def literals(end):
        nonlocal lit
        while end - lit >= 4:
            r = min(112, (end - lit) & ~3); out.append(0xE0 | (r - 4) >> 2); out.extend(d[lit:lit + r]); lit += r
    def put(j):
        k = d[j:j + 3]
        if len(k) == 3: prev[j] = heads.get(k, -1); heads[k] = j
    while i < n:
        best = off = 0; c = heads.get(d[i:i + 3], -1) if i + 3 <= n else -1; t = 0; lim = min(1028, n - i)
        while c >= 0 and i - c <= 131072 and t < 24 and best < lim:
            if d[c:c + best + 1] == d[i:i + best + 1]:
                l = best + 1
                while l + 32 <= lim and d[c + l:c + l + 32] == d[i + l:i + l + 32]: l += 32
                while l < lim and d[c + l] == d[i + l]: l += 1
                o = i - c
                if l > best and ((l >= 3 and o <= 1024) or (l >= 4 and o <= 16384) or l >= 5): best, off = l, o
            c = prev[c]; t += 1
        if not best: put(i); i += 1; continue
        literals(i); l = i - lit; o = off - 1
        if best <= 10 and off <= 1024: out += bytes((o >> 3 & 0x60 | best - 3 << 2 | l, o & 255))
        elif best <= 67 and off <= 16384: out += bytes((0x80 | best - 4, l << 6 | o >> 8, o & 255))
        else:
            c = best - 5; out += bytes((0xC0 | o >> 12 & 16 | c >> 6 & 12 | l, o >> 8 & 255, o & 255, c & 255))
        out += d[lit:i]
        for j in range(i, i + best): put(j)
        i += best; lit = i
    literals(n); out.append(0xFC | n - lit); out += d[lit:]
    return bytes(out)


def big_entries(d):
    """[(name, directory offset, data)]"""
    if d[:4] != b'BIGF': raise ValueError('not a BIGF archive')
    p = 16; r = []
    for _ in range(struct.unpack_from('>I', d, 8)[0]):
        o, s = struct.unpack_from('>II', d, p); e = d.index(0, p + 8)
        if o + s > len(d): raise ValueError('entry outside the file')
        r.append((d[p + 8:e].decode('latin1'), p, d[o:o + s])); p = e + 1
    return r


def big_pack(orig, datas, tag=b''):
    first = struct.unpack_from('>I', orig, 16)[0]; out = bytearray(orig[:first])
    for (_, at, _), b in zip(big_entries(orig), datas):
        out += bytes(-len(out) % 64); struct.pack_into('>II', out, at, len(out), len(b)); out += b
    out += bytes(-len(out) % 64)
    struct.pack_into('<I', out, 4, len(out))      # the end tag is not counted
    return bytes(out) + tag


def tiled(w, h, pitch, bpe):
    """Element index in the tiled surface for every (y, x): XGAddress2DTiledOffset."""
    y, x = np.mgrid[0:h, 0:w]; lb = {4: 2, 8: 3, 16: 4}[bpe]
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (lb + 7); micro = ((x & 7) + ((y & 6) << 2)) << lb
    o = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + lb)) + ((y & 1) << 4)
    return (((o & ~511) << 3) + ((o & 448) << 2) + (o & 63) + ((y & 16) << 7) + ((((y & 8) >> 2) + (x >> 3) & 3) << 6)) >> lb


def swapped(a, unit):
    return a.reshape(-1, unit)[:, ::-1].reshape(a.shape)


# "XPR2", header size, (data size), 1 resource; "TX2D", offset, size, name offset; end; D3D resource header
WRAP = (struct.pack('>4s3I4s3I', b'XPR2', 84, 0, 1, b'TX2D', 32, 52, 24) + bytes(4) + b'strName\0'
        + struct.pack('>7I', 3, 1, 0, 0, 0, 0xFFFF0000, 0xFFFF0000))


def dds_info(d):
    h, w = struct.unpack_from('<2I', d, 12); mips = struct.unpack_from('<I', d, 28)[0]; cc = d[84:88]
    if mips > 1 or struct.unpack_from('<I', d, 112)[0]: raise ValueError('mip levels, cube or volume textures are not handled')
    if cc in FMT: fmt, side, bpe = FMT[cc]
    elif cc == bytes(4) and struct.unpack_from('<5I', d, 88) == (32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000): fmt, side, bpe = 6, 1, 4
    else: raise ValueError(f'texture format {cc} is not handled')
    ew, eh = -(-w // side), -(-h // side)
    if len(d) - 128 != ew * eh * bpe: raise ValueError('unexpected DDS size')
    return w, h, fmt, side, bpe, ew, eh


def widened(d):
    """A BGRA picture with a side of 16 px or less, grown to 32 by repeating its last row or column. The 360 keeps the
    texels of such small pictures at another place in memory (the packed mip tail), so as they are they would show
    empty: seen Dec 25 as a popup box without its middle. Shapes give texture places in texels, so nothing moves."""
    w, h, fmt, side, bpe, ew, eh = dds_info(d)
    if min(w, h) > 16: return d
    if fmt != 6: raise ValueError('a compressed picture with a side of 16 px or less is not handled')
    W, H = (max(v, 32) if v <= 16 else v for v in (w, h)); head = bytearray(d[:128]); struct.pack_into('<2I', head, 12, H, W)
    if struct.unpack_from('<I', d, 20)[0] == w * 4: struct.pack_into('<I', head, 20, W * 4)
    elif struct.unpack_from('<I', d, 20)[0] == w * h * 4: struct.pack_into('<I', head, 20, W * H * 4)
    a = np.frombuffer(d, np.uint8, offset=128).reshape(h, w, 4)
    return bytes(head) + np.pad(a, ((0, H - h), (0, W - w), (0, 0)), 'edge').tobytes()


def dds_to_xpr2(d):
    d = widened(d)
    w, h, fmt, side, bpe, ew, eh = dds_info(d); pitch = ew + 31 & ~31; rows = eh + 31 & ~31
    src = np.frombuffer(d, np.uint8, offset=128).reshape(eh, ew, bpe)
    out = np.zeros((pitch * rows, bpe), np.uint8)
    out[tiled(ew, eh, pitch, bpe)] = swapped(src, 4 if fmt == 6 else 2)
    fetch = struct.pack('>6I', 0x80000002 | pitch * side // 32 << 22, (2 if fmt == 6 else 1) << 6 | fmt, h - 1 << 13 | w - 1,
                        0xC14 if fmt == 6 else 0xD10, 0, 0xA00)      # component order; one level; 2D
    b = bytearray(WRAP + fetch + out.tobytes()); struct.pack_into('>I', b, 8, out.size)
    return bytes(b)


def xpr2_texels(b):
    """The texels in DDS order, from the header alone."""
    d0, d1, d2 = struct.unpack_from('>3I', b, 72); fmt = d1 & 63; side, bpe = {6: (1, 4), 0x12: (4, 8)}.get(fmt, (4, 16))
    w, h = (d2 & 8191) + 1, (d2 >> 13 & 8191) + 1; ew, eh = -(-w // side), -(-h // side)
    t = np.frombuffer(b, np.uint8, offset=96).reshape(-1, bpe)[tiled(ew, eh, (d0 >> 22 & 511) * 32 // side, bpe)]
    return swapped(t, {1: 2, 2: 4}[d1 >> 6 & 3]).tobytes()


def convert(orig, tag=b''):
    datas = []; n = 0
    for name, _, b in big_entries(orig):
        packed = b[1:2] == b'\xfb'; d = unrefpack(b) if packed else b
        if d[:4] == b'DDS ':
            x = dds_to_xpr2(d); n += 1; b = refpack(x) if packed else x
        elif d[:4] == b'XPR2': raise ValueError('already an Xbox 360 file')
        datas.append(b)
    out = big_pack(orig, datas, tag)
    for (a, _, x), (c, _, y) in zip(big_entries(orig), big_entries(out), strict=True):
        dx = unrefpack(x) if x[1:2] == b'\xfb' else x; dy = unrefpack(y) if y[1:2] == b'\xfb' else y
        if a != c or (xpr2_texels(dy) != widened(dx)[128:] if dx[:4] == b'DDS ' else x != y): raise ValueError(f'read-back check failed on entry {a}')
    return out, n


def stock_tag(stock, rel):
    """The end tag of the stock file a mod file replaces (broadcast/<decade>/fe/... replaces fe/...)."""
    parts = rel.parts; f = stock / pathlib.Path(*parts[parts.index('fe'):]) if stock and 'fe' in parts else None
    if not f or not f.is_file(): return b''
    b = f.read_bytes(); n = struct.unpack_from('<I', b, 4)[0]
    return b[n:] if len(b) - n == 16 else b''


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('src', type=pathlib.Path); ap.add_argument('dst', type=pathlib.Path); ap.add_argument('--stock', type=pathlib.Path)
    a = ap.parse_args()
    files = [a.src] if a.src.is_file() else sorted(p for p in a.src.rglob('*') if p.is_file())
    for f in files:
        to = a.dst if a.src.is_file() else a.dst / f.relative_to(a.src); to.parent.mkdir(parents=True, exist_ok=True)
        if f.suffix.lower() != '.big': shutil.copyfile(f, to); print('copied', to); continue
        out, n = convert(f.read_bytes(), stock_tag(a.stock, f if a.src.is_file() else f.relative_to(a.src))); to.write_bytes(out); print(f'{to}: {n} pictures converted, checked')


if __name__ == '__main__':
    main()
