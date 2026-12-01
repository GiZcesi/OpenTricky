"""Texture banks straight from a Slopesmith export (no PS2 step).

The export ships every texture of the map as a PNG (its own and the original game's it borrows),
its terrain lightmaps as PNGs, and names the sky's source course. These build the Xbox banks:

  colour_entry(rgba)          one main-bank (.xsh) entry: DXT1 when opaque, else DXT3, 4 levels
  lightmap_entry_png(rgba)    one lightmap (_L.xsh) entry, the same texels the PS2 route gives
                              (Snowknife halves the PNG's colours, rounding up; texconv maps those)
  bump_entry_rgba(rgba)       one bump (_B.xsh) entry from a terrain texture
  xsh_entries(xsh)            the entries of an existing Xbox bank, to copy as they are
  sky_members(big, stem)      a course's Xbox sky (_sky.xbd, _sky.xsh, _sky.map) for another stem
"""
import struct, numpy as np
from dxtenc import encode_dxt, box_mips
from bumpgen import lum_raw, bump_normals
from texconv import REC69, _pack565
from shape import bank


def load_png(path, alpha_mode=None):
    """RGBA uint8 array. alpha_mode from TextureAlpha.overrides.json: 'opaque' drops the alpha."""
    from PIL import Image
    a = np.array(Image.open(path).convert('RGBA'))
    if alpha_mode == 'opaque':
        a[..., 3] = 255
    return a


def colour_entry(img, levels=4, sky=False):
    h, w = img.shape[:2]
    levels = max(1, min(levels, int(np.log2(min(w, h))) - 1))   # no level below 4x4
    opaque = img[..., 3].min() == 255
    data = b''.join(encode_dxt(m, 1 if opaque else 3) for m in box_mips(img, levels))
    data += b'\0' * (-len(data) % 16)                           # pixel data padded to 16 bytes (retail)
    if sky:
        data += b'\0' * 16                                       # sky entries carry 16 extra zero bytes (retail)
    return dict(type=0x60 if opaque else 0x61, w=w, h=h, mips=levels - 1, data=data)


def lightmap_entry_png(img, used=None):
    """img: the export's lightmap PNG (RGBA). Same result as the PS2 route: the PS2 texel is
    (png + 1) // 2 with the alpha kept, and texconv.lightmap_entry maps that."""
    p = img.reshape(-1, 4).astype(int)
    rgb = ((p[:, :3] + 1) // 2).astype(float)
    a = p[:, 3:4].astype(float)
    L = np.clip(np.rint((0.5 - rgb / 255) * (a / 128) * 255), 0, 255).astype(np.uint8)
    if used is not None:
        L[~used.reshape(-1)] = 0
    bgra = np.c_[L[:, 2], L[:, 1], L[:, 0], np.full(len(L), 255, np.uint8)].astype(np.uint8)
    return dict(type=0x7D, w=img.shape[1], h=img.shape[0], mips=0, data=bgra.tobytes())


def bump_entry_rgba(img, k=0.05):
    """As texconv.bump_entry, from the PNG: its colours halved as the PS2 bank holds them, so the
    bumps come out as strong as before."""
    half = ((img[..., :3].astype(int) + 1) // 2)
    N = bump_normals(lum_raw(half), k)
    levels = [N]
    for _ in range(3):
        a = levels[-1]; h, w = a.shape[:2]
        if h < 2 or w < 2:
            break
        b = a.reshape(h // 2, 2, w // 2, 2, 3).mean((1, 3)); levels.append(b / np.linalg.norm(b, axis=-1, keepdims=True))
    return dict(type=0x78, w=N.shape[1], h=N.shape[0], mips=len(levels) - 1,
                data=b''.join(_pack565(l) for l in levels), extra_records=[REC69])


def xsh_entries(xsh):
    """Entries of an Xbox SHPX bank in shpx.write_bank's form, unchanged."""
    _, _, E = bank(xsh)
    out = []
    for e in E:
        raw = e['raw']
        nxt = int.from_bytes(raw[1:4], 'little')
        w, h = struct.unpack_from('<HH', raw, 4)
        mips = struct.unpack_from('<H', raw, 14)[0] >> 12
        data = raw[16:nxt]
        tail, o = [], nxt
        if o < len(raw) and raw[o] == 0x70:                     # the name record, then any extras
            n2 = int.from_bytes(raw[o + 1:o + 4], 'little')
            o += 16
            while n2 and o < len(raw) and raw[o] not in (0,):
                t_n = int.from_bytes(raw[o + 1:o + 4], 'little')
                tail.append(raw[o:o + (t_n or 16)])
                if not t_n:
                    break
                o += t_n
        out.append(dict(type=raw[0], w=w, h=h, mips=mips, data=data, extra_records=tail))
    return out


def sky_members(big_bytes, src_stem):
    """The Xbox sky of course `src_stem` (e.g. 'snow') from its .big: {'_sky.xbd': ..., '_sky.xsh': ..., '_sky.map': ...}."""
    from big import entries
    from refpack import unpack
    _, es = entries(big_bytes)
    out = {}
    for n, o, s in es:
        base = n.split('/')[-1].lower()
        for suf in ('_sky.xbd', '_sky.xsh', '_sky.map'):
            if base == src_stem.lower() + suf:
                d = big_bytes[o:o + s]
                out[suf] = unpack(d) if d[:2] in (b'\x10\xfb', b'\x11\xfb', b'\x90\xfb') else d
    return out
