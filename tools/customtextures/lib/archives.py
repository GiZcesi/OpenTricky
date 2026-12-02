"""EA archives of the game (.big): BIGF (data/char/texxbx.big) and c0fb
(data/textures/xboxload.big, the courses), and RefPack, the compression of
their members."""
import struct


def big_members(data):
    """[(name, bytes)] of an archive, members decompressed. Raises ValueError
    when the data is not an archive this knows."""
    out = []
    if data[:4] in (b"BIGF", b"BIG4"):
        n, = struct.unpack_from(">I", data, 8)
        q = 16
        for _ in range(n):
            off, size = struct.unpack_from(">II", data, q)
            q += 8
            e = data.index(b"\0", q)
            name = data[q:e].decode("latin1")
            q = e + 1
            out.append((name, unpack_if_refpack(data[off:off + size])))
        return out
    if data[:2] == b"\xc0\xfb":
        n = struct.unpack_from(">H", data, 4)[0]
        q = 6
        for _ in range(n):
            off = int.from_bytes(data[q:q + 3], "big")
            size = int.from_bytes(data[q + 3:q + 6], "big")
            q += 6
            e = data.index(b"\0", q)
            name = data[q:e].decode("latin1")
            q = e + 1
            out.append((name, unpack_if_refpack(data[off:off + size])))
        return out
    raise ValueError("not an EA archive")


def unpack_if_refpack(blob):
    if len(blob) > 5 and blob[1] == 0xFB and blob[0] in (0x10, 0x11, 0x90, 0x91):
        return refpack_unpack(blob)
    return blob


def refpack_unpack(s):
    """Decompress RefPack (EA's LZ77 variant)."""
    flags = s[0]
    p = 2
    big = flags & 0x80
    n = 4 if big else 3
    if flags & 0x01:            # a compressed-size field first
        p += n
    size = int.from_bytes(s[p:p + n], "big")
    p += n
    o = bytearray(size)
    w = 0
    ln = len(s)
    while p < ln:
        b0 = s[p]
        if b0 < 0x80:
            b1 = s[p + 1]
            p += 2
            lit = b0 & 3
            length = ((b0 & 0x1C) >> 2) + 3
            dist = ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = s[p + 1], s[p + 2]
            p += 3
            lit = b1 >> 6
            length = (b0 & 0x3F) + 4
            dist = ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = s[p + 1], s[p + 2], s[p + 3]
            p += 4
            lit = b0 & 3
            length = ((b0 & 0x0C) << 6) + b3 + 5
            dist = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            lit = ((b0 & 0x1F) << 2) + 4
            p += 1
            o[w:w + lit] = s[p:p + lit]
            w += lit
            p += lit
            continue
        else:
            lit = b0 & 3
            p += 1
            o[w:w + lit] = s[p:p + lit]
            w += lit
            break
        o[w:w + lit] = s[p:p + lit]
        w += lit
        p += lit
        src = w - dist
        if dist >= length:
            o[w:w + length] = o[src:src + length]
            w += length
        else:
            for _ in range(length):
                o[w] = o[src]
                w += 1
                src += 1
    return bytes(o[:w])
