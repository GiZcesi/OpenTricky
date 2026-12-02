"""SHPX texture banks (.xsh), the Xbox version's texture files.

A bank:   "SHPX", u32 file size, u32 count, 4-byte group ("G277", "G278", ...),
          then per texture a 4-character name and a u32 offset.
A texture is a chain of records. Each record starts with a u8 type and a u24
offset to the next record (0 = the last one, which runs to the next texture).
The first record is the picture: u16 width, u16 height, four u16 more (the
last one's top four bits = extra mip levels, 0 on every texture of the game),
then the pixels. Records after it: 0x2A (the palette of an 8-bit texture),
0x7C, 0x70 (the texture's long name), kept as they are.

Picture formats of the game:
  0x60 DXT1   0x61 DXT3   0x62 DXT5
  0x7D 32-bit BGRA, stored linear (the game swizzles some at load)
  0x78 16-bit 565   0x6D 16-bit 4444   0x7B 8-bit with a 0x2A palette (BGRA)
"""
import struct
import numpy as np

FILL = b"Buy ERTS"

FORMAT_NAMES = {0x60: "DXT1", 0x61: "DXT3", 0x62: "DXT5", 0x7D: "32-bit", 0x78: "565",
                0x6D: "4444", 0x7B: "8-bit palette"}
DXT_FORMATS = (0x60, 0x61, 0x62)


class Texture:
    """One texture of a bank. `records` holds every record after the picture,
    each as (type, bytes) with its own header."""

    def __init__(self, tag, fmt, w, h, extra8, pixels, pixel_tail, records):
        self.tag = tag              # the 4-character name in the directory
        self.fmt = fmt
        self.w = w
        self.h = h
        self.extra8 = extra8        # the eight header bytes after width and height
        self.pixels = pixels        # the picture's bytes (level 0, as stored)
        self.pixel_tail = pixel_tail  # padding after them inside the picture record
        self.records = records
        self.modified = False

    @property
    def long_name(self):
        for t, b in self.records:
            if t == 0x70 and len(b) >= 16:
                n = b[4:16].split(b"\0", 1)[0].decode("latin1", "replace")
                if n:
                    return n
        return self.tag

    @property
    def format_name(self):
        return FORMAT_NAMES.get(self.fmt, "0x%02X" % self.fmt)

    def palette(self):
        """BGRA palette (256 x 4 uint8) of an 8-bit texture, else None."""
        for t, b in self.records:
            if t == 0x2A and len(b) >= 16 + 1024:
                return np.frombuffer(b, np.uint8, 1024, 16).reshape(256, 4)
        return None

    def rgba(self):
        """The picture as an (h, w, 4) RGBA uint8 array."""
        return decode(self.fmt, self.w, self.h, self.pixels, self.palette())

    def level0_keys(self):
        """The keys OpenTricky knows this picture by: FNV-1a 64 of its level-0
        bytes as the game holds them in memory (DXT as stored; uncompressed
        both linear and swizzled, since the game swizzles some at load)."""
        if getattr(self, "_keys", None) is None:
            self._keys = self._compute_keys()
        return self._keys

    def _compute_keys(self):
        n = level0_size(self.fmt, self.w, self.h)
        raw = self.pixels[:n]
        if self.fmt in DXT_FORMATS:
            return [fnv64(raw)]
        bpp = {0x7D: 4, 0x78: 2, 0x6D: 2, 0x7B: 1}.get(self.fmt)
        if not bpp or len(raw) < self.w * self.h * bpp:
            return [fnv64(raw)]
        lin = np.frombuffer(raw, np.uint8).reshape(self.w * self.h, bpp)
        swz = np.empty_like(lin)
        swz[morton(self.w, self.h).reshape(-1)] = lin
        return [fnv64(lin.tobytes()), fnv64(swz.tobytes())]

    def replaced(self, rgba, fmt=None):
        """A copy of this texture showing `rgba` ((h, w, 4) uint8, any size),
        encoded in `fmt` (default: this texture's format when it can be
        written, else 32-bit)."""
        h, w = rgba.shape[:2]
        if fmt is None:
            fmt = self.fmt
        if fmt == 0x60 and rgba[..., 3].min() < 255:
            fmt = 0x61              # DXT1 keeps no alpha here: DXT3 instead
        if fmt not in (0x60, 0x61, 0x7D):
            fmt = 0x7D
        pixels = encode(fmt, rgba)
        tail = b"\0" * 16 if fmt in DXT_FORMATS else b""
        records = [(t, b) for t, b in self.records if not (t == 0x2A and fmt != 0x7B)]
        extra8 = bytearray(self.extra8)
        extra8[6:8] = struct.pack("<H", struct.unpack_from("<H", extra8, 6)[0] & 0x0FFF)  # no mips
        t = Texture(self.tag, fmt, w, h, bytes(extra8), pixels, tail, records)
        t.modified = True
        if t.records:                 # the last record runs to the next texture: no padding of its own
            rt, rb = t.records[-1]
            if rt == 0x70 and len(rb) > 16:
                t.records[-1] = (rt, rb[:16])
        return t


class Bank:
    def __init__(self, group, textures, head_gap=None):
        self.group = group
        self.textures = textures
        self.head_gap = head_gap      # the bytes between the directory and the first texture

    @classmethod
    def parse(cls, data):
        if data[:4] != b"SHPX":
            raise ValueError("not a SHPX texture bank")
        n, = struct.unpack_from("<I", data, 8)
        group = data[12:16]
        tags, offs = [], []
        for i in range(n):
            tags.append(data[16 + 8 * i:20 + 8 * i].decode("latin1"))
            offs.append(struct.unpack_from("<I", data, 20 + 8 * i)[0])
        ends = sorted(set(offs + [len(data)]))
        textures = []
        for tag, off in zip(tags, offs):
            end = next(e for e in ends if e > off)
            textures.append(_parse_texture(tag, data, off, end))
        head = 16 + 8 * n
        head_gap = data[head:offs[0]] if n and offs[0] >= head and offs[0] == min(offs) else None
        return cls(group, textures, head_gap)

    def write(self):
        """The bank's bytes. An unchanged bank comes out byte for byte as it
        was read; after a replaced picture the next one starts on 128 bytes,
        as the game's own banks do."""
        n = len(self.textures)
        buf = bytearray(b"SHPX" + b"\0" * 4 + struct.pack("<I", n) + self.group)
        dirpos = len(buf)
        buf += b"\0" * (8 * n)
        offs = []
        realign = False
        for k, t in enumerate(self.textures):
            if k == 0 and self.head_gap is not None:
                buf += self.head_gap
            elif realign or k == 0:
                pos = len(buf)
                pos += (-(pos + 16)) % 128        # pixels start on 128 bytes
                gap = pos - len(buf)
                if gap:
                    buf += (FILL + b"\0" * gap)[:gap]
            realign = t.modified
            offs.append(len(buf))
            body = t.pixels + t.pixel_tail
            nxt = 16 + len(body) if t.records else 0
            buf += bytes([t.fmt]) + nxt.to_bytes(3, "little") + struct.pack("<HH", t.w, t.h) + t.extra8
            buf += body
            for k, (rt, rb) in enumerate(t.records):
                rb = bytearray(rb)
                if k + 1 < len(t.records):
                    if int.from_bytes(rb[1:4], "little") == 0:
                        rb[1:4] = len(rb).to_bytes(3, "little")
                else:
                    rb[1:4] = b"\0\0\0"
                buf += rb
        for i, (t, o) in enumerate(zip(self.textures, offs)):
            struct.pack_into("<4sI", buf, dirpos + 8 * i, t.tag.encode("latin1")[:4].ljust(4, b"\0"), o)
        struct.pack_into("<I", buf, 4, len(buf))
        return bytes(buf)


def _parse_texture(tag, data, off, end):
    fmt = data[off]
    nxt = int.from_bytes(data[off + 1:off + 4], "little")
    w, h = struct.unpack_from("<HH", data, off + 4)
    extra8 = data[off + 8:off + 16]
    pic_end = off + nxt if nxt else end
    body = data[off + 16:pic_end]
    n = level0_size(fmt, w, h)
    pixels, tail = body[:n], body[n:]
    records = []
    o = pic_end if nxt else end
    while o < end and o + 4 <= end:
        rt = data[o]
        rn = int.from_bytes(data[o + 1:o + 4], "little")
        r_end = o + rn if rn else end
        if r_end > end or r_end <= o:
            r_end = end
        records.append((rt, data[o:r_end]))
        if not rn:
            break
        o = r_end
    return Texture(tag, fmt, w, h, extra8, pixels, tail, records)


def level0_size(fmt, w, h):
    if fmt == 0x60:
        return ((w + 3) // 4) * ((h + 3) // 4) * 8
    if fmt in (0x61, 0x62):
        return ((w + 3) // 4) * ((h + 3) // 4) * 16
    return w * h * {0x7D: 4, 0x78: 2, 0x6D: 2, 0x7B: 1}.get(fmt, 4)


# -- keys ----------------------------------------------------------------------------

def fnv64(b):
    """FNV-1a 64 over 8-byte little-endian words, then the tail bytes
    (as OpenTricky's nv2a_hdtex.c and nv2a_modtex.c)."""
    h = 0xCBF29CE484222325
    m = 0xFFFFFFFFFFFFFFFF
    n = len(b) // 8
    for v in np.frombuffer(b, "<u8", n).tolist():
        h = ((h ^ v) * 0x100000001B3) & m
    for v in b[n * 8:]:
        h = ((h ^ v) * 0x100000001B3) & m
    return h


def morton(w, h):
    ys, xs = np.mgrid[0:h, 0:w]
    res = np.zeros((h, w), np.int64)
    wb, hb = w.bit_length() - 1, h.bit_length() - 1
    i = j = ob = 0
    while i < wb or j < hb:
        if i < wb:
            res |= ((xs >> i) & 1) << ob
            ob += 1
            i += 1
        if j < hb:
            res |= ((ys >> j) & 1) << ob
            ob += 1
            j += 1
    return res


# -- decoding ------------------------------------------------------------------------

def _565(c):
    c = c.astype(np.int32)
    return np.stack([(c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31], -1)


def decode_dxt(data, w, h, kind):
    bw, bh = (w + 3) // 4, (h + 3) // 4
    bs = 8 if kind == 1 else 16
    raw = np.frombuffer(data, np.uint8, bw * bh * bs).reshape(bh * bw, bs)
    col = raw[:, bs - 8:]
    c0 = col[:, 0].astype(np.uint32) | (col[:, 1].astype(np.uint32) << 8)
    c1 = col[:, 2].astype(np.uint32) | (col[:, 3].astype(np.uint32) << 8)
    bits = (col[:, 4].astype(np.uint32) | (col[:, 5].astype(np.uint32) << 8) |
            (col[:, 6].astype(np.uint32) << 16) | (col[:, 7].astype(np.uint32) << 24))
    p0, p1 = _565(c0), _565(c1)
    four = (c0 > c1) | (kind != 1)
    p2 = np.where(four[:, None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
    p3 = np.where(four[:, None], (p0 + 2 * p1) // 3, 0)
    pal = np.stack([p0, p1, p2, p3], 1)
    idx = (bits[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    rgb = np.take_along_axis(pal, idx[:, :, None].astype(np.int64).repeat(3, 2), 1)
    if kind == 1:
        a = np.where((~four[:, None]) & (idx == 3), 0, 255)
    elif kind == 3:
        ab = raw[:, :8].astype(np.int32)
        a = np.stack([(ab[:, k // 2] >> (4 * (k & 1))) & 15 for k in range(16)], 1) * 17
    else:
        ab = raw[:, :8]
        a0 = ab[:, 0].astype(np.int32)
        a1 = ab[:, 1].astype(np.int32)
        bits_a = np.zeros(len(ab), np.uint64)
        for k in range(6):
            bits_a |= ab[:, 2 + k].astype(np.uint64) << np.uint64(8 * k)
        ai = ((bits_a[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int32)
        eight = (a0 > a1)[:, None]
        k = np.arange(8)
        t8 = np.where(k == 0, a0[:, None], np.where(k == 1, a1[:, None],
                      ((8 - k) * a0[:, None] + (k - 1) * a1[:, None]) // 7))
        t6 = np.where(k == 0, a0[:, None], np.where(k == 1, a1[:, None],
                      np.where(k < 6, ((6 - k) * a0[:, None] + (k - 1) * a1[:, None]) // 5,
                               np.where(k == 6, 0, 255))))
        table = np.where(eight, t8, t6)
        a = np.take_along_axis(table, ai, 1)
    out = np.concatenate([rgb, a[:, :, None]], 2).astype(np.uint8)
    out = out.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return np.ascontiguousarray(out[:h, :w])


def decode(fmt, w, h, pixels, palette=None):
    if fmt == 0x60:
        return decode_dxt(pixels, w, h, 1)
    if fmt == 0x61:
        return decode_dxt(pixels, w, h, 3)
    if fmt == 0x62:
        return decode_dxt(pixels, w, h, 5)
    if fmt == 0x7D:
        return np.frombuffer(pixels, np.uint8, w * h * 4).reshape(h, w, 4)[:, :, [2, 1, 0, 3]].copy()
    if fmt in (0x78, 0x6D):
        c = np.frombuffer(pixels, "<u2", w * h).reshape(h, w).astype(np.int32)
        if fmt == 0x78:
            return np.concatenate([_565(c), np.full((h, w, 1), 255)], 2).astype(np.uint8)
        return (np.stack([(c >> 8) & 15, (c >> 4) & 15, c & 15, c >> 12], -1) * 17).astype(np.uint8)
    if fmt == 0x7B and palette is not None:
        idx = np.frombuffer(pixels, np.uint8, w * h).reshape(h, w)
        return palette[:, [2, 1, 0, 3]][idx].copy()
    raise ValueError("texture format 0x%02X is not supported" % fmt)


# -- encoding ------------------------------------------------------------------------

def encode(fmt, rgba):
    if fmt == 0x7D:
        return np.ascontiguousarray(rgba[:, :, [2, 1, 0, 3]]).tobytes()
    if fmt == 0x60:
        return encode_dxt(rgba, 1)
    if fmt == 0x61:
        return encode_dxt(rgba, 3)
    raise ValueError("cannot write format 0x%02X" % fmt)


def _to565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.int64)
    return (((c[..., 0] * 31 + 127) // 255) << 11) | (((c[..., 1] * 63 + 127) // 255) << 5) | ((c[..., 2] * 31 + 127) // 255)


def _from565(v):
    return np.stack([((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31], -1).astype(float)


def _blocks(img):
    h, w = img.shape[:2]
    H, W = (h + 3) // 4 * 4, (w + 3) // 4 * 4
    if (h, w) != (H, W):
        img = np.pad(img, ((0, H - h), (0, W - w), (0, 0)), mode="edge")
    return img.reshape(H // 4, 4, W // 4, 4, img.shape[2]).transpose(0, 2, 1, 3, 4).reshape(-1, 16, img.shape[2])


def _fit_colours(px):
    """px (n, 16, 3) float -> endpoints e0 > e1 (565) and 2-bit indices (n, 16):
    principal axis fit, then two least-squares refinements."""
    mean = px.mean(1, keepdims=True)
    c = px - mean
    cov = np.einsum("nki,nkj->nij", c, c)
    v = np.ones((len(px), 3))
    for _ in range(8):
        v = np.einsum("nij,nj->ni", cov, v)
        v /= np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)
    t = np.einsum("nki,ni->nk", c, v)
    lo = mean[:, 0] + v * t.min(1)[:, None]
    hi = mean[:, 0] + v * t.max(1)[:, None]
    for _ in range(3):
        e0 = _to565(hi)
        e1 = _to565(lo)
        swap = e0 < e1
        e0, e1 = np.where(swap, e1, e0), np.where(swap, e0, e1)
        same = e0 == e1
        e1 = np.where(same & (e1 > 0), e1 - 1, e1)
        e0 = np.where(same & (e1 == e0), e0 + 1, e0)
        p0, p1 = _from565(e0), _from565(e1)
        pal = np.stack([p0, p1, (2 * p0 + p1) / 3, (p0 + 2 * p1) / 3], 1)
        d = ((px[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)
        idx = d.argmin(2)
        a = np.array([1.0, 0.0, 2 / 3, 1 / 3])[idx]
        b = 1 - a
        a11 = (a * a).sum(1)
        a22 = (b * b).sum(1)
        a12 = (a * b).sum(1)
        det = a11 * a22 - a12 * a12
        ok = np.abs(det) > 1e-6
        r0 = np.einsum("nk,nki->ni", a, px)
        r1 = np.einsum("nk,nki->ni", b, px)
        dd = np.where(ok, det, 1)[:, None]
        hi = np.where(ok[:, None], (a22[:, None] * r0 - a12[:, None] * r1) / dd, hi)
        lo = np.where(ok[:, None], (a11[:, None] * r1 - a12[:, None] * r0) / dd, lo)
    return e0, e1, idx


def encode_dxt(rgba, kind):
    """(h, w, 4) uint8 RGBA -> DXT1 (kind 1, opaque) or DXT3 (kind 3) bytes."""
    B = _blocks(rgba.astype(float))
    e0, e1, idx = _fit_colours(B[:, :, :3])
    bits = (idx.astype(np.uint64) << (np.uint64(2) * np.arange(16, dtype=np.uint64))).sum(1, dtype=np.uint64)
    colour = np.zeros(len(B), dtype=[("c0", "<u2"), ("c1", "<u2"), ("bits", "<u4")])
    colour["c0"] = e0
    colour["c1"] = e1
    colour["bits"] = bits.astype(np.uint32)
    if kind == 1:
        return colour.tobytes()
    a4 = np.clip(np.rint(B[:, :, 3] / 17), 0, 15).astype(np.uint64)
    abits = (a4 << (np.uint64(4) * np.arange(16, dtype=np.uint64))).sum(1, dtype=np.uint64)
    full = np.zeros(len(B), dtype=[("a", "<u8"), ("c", colour.dtype)])
    full["a"] = abits
    full["c"] = colour
    return full.tobytes()
