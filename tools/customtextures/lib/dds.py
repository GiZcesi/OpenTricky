"""DDS files: written as the game's own data (DXT1/DXT3/DXT5 copied as they
are, anything else as 32-bit A8R8G8B8), read from DXT1/3/5 or uncompressed
32/24-bit files (the first mip level)."""
import struct
import numpy as np

from shpx import decode_dxt

DDSD_CAPS, DDSD_HEIGHT, DDSD_WIDTH, DDSD_PITCH = 0x1, 0x2, 0x4, 0x8
DDSD_PIXELFORMAT, DDSD_LINEARSIZE = 0x1000, 0x80000
DDPF_ALPHAPIXELS, DDPF_FOURCC, DDPF_RGB = 0x1, 0x4, 0x40
DDSCAPS_TEXTURE = 0x1000


def _header(w, h, flags, pitch_or_size, pf):
    hdr = struct.pack("<4sIIIIIII", b"DDS ", 124, DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT | flags,
                      h, w, pitch_or_size, 0, 1)
    hdr += b"\0" * 44
    hdr += pf
    hdr += struct.pack("<IIIII", DDSCAPS_TEXTURE, 0, 0, 0, 0)
    return hdr


def write_dds(fmt, w, h, pixels, rgba):
    """DDS bytes of a game texture: its own DXT data when it is DXT, else rgba as 32-bit."""
    fourcc = {0x60: b"DXT1", 0x61: b"DXT3", 0x62: b"DXT5"}.get(fmt)
    if fourcc:
        pf = struct.pack("<II4sIIIII", 32, DDPF_FOURCC, fourcc, 0, 0, 0, 0, 0)
        return _header(w, h, DDSD_LINEARSIZE, len(pixels), pf) + pixels
    pf = struct.pack("<II4sIIIII", 32, DDPF_RGB | DDPF_ALPHAPIXELS, b"\0\0\0\0", 32,
                     0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    bgra = np.ascontiguousarray(rgba[:, :, [2, 1, 0, 3]]).tobytes()
    return _header(w, h, DDSD_PITCH, w * 4, pf) + bgra


def read_dds(data):
    """(h, w, 4) RGBA uint8 of a DDS file's first level."""
    if data[:4] != b"DDS ":
        raise ValueError("not a DDS file")
    h, w = struct.unpack_from("<II", data, 12)
    pf_flags, fourcc, bits, rm, gm, bm, am = struct.unpack_from("<I4sIIIII", data, 80)
    off = 128
    if pf_flags & DDPF_FOURCC:
        if fourcc == b"DX10":
            dxgi, = struct.unpack_from("<I", data, 128)
            off = 148
            fourcc = {71: b"DXT1", 72: b"DXT1", 74: b"DXT3", 75: b"DXT3", 77: b"DXT5", 78: b"DXT5"}.get(dxgi)
            if fourcc is None:
                if dxgi in (87, 91):        # B8G8R8A8
                    return np.frombuffer(data, np.uint8, w * h * 4, off).reshape(h, w, 4)[:, :, [2, 1, 0, 3]].copy()
                if dxgi in (28, 29):        # R8G8B8A8
                    return np.frombuffer(data, np.uint8, w * h * 4, off).reshape(h, w, 4).copy()
                raise ValueError("DDS format %d is not supported (save as DXT1, DXT3, DXT5 or 32-bit)" % dxgi)
        kind = {b"DXT1": 1, b"DXT3": 3, b"DXT5": 5, b"DXT2": 3, b"DXT4": 5}.get(fourcc)
        if kind is None:
            raise ValueError("DDS compression %r is not supported (save as DXT1, DXT3, DXT5 or 32-bit)" % fourcc)
        return decode_dxt(data[off:], w, h, kind)
    if pf_flags & DDPF_RGB and bits in (24, 32):
        bpp = bits // 8
        pitch = struct.unpack_from("<I", data, 20)[0] if struct.unpack_from("<I", data, 8)[0] & DDSD_PITCH else w * bpp
        if pitch < w * bpp:
            pitch = w * bpp
        rows = np.frombuffer(data, np.uint8, pitch * h, off).reshape(h, pitch)[:, :w * bpp]
        px = rows.reshape(h, w, bpp).astype(np.uint32)
        word = np.zeros((h, w), np.uint32)
        for k in range(bpp):
            word |= px[:, :, k] << (8 * k)

        def chan(mask, default):
            if not mask:
                return np.full((h, w), default, np.uint8)
            shift = (mask & -mask).bit_length() - 1
            top = mask >> shift
            return ((word & mask) >> shift) * 255 // top
        out = np.stack([chan(rm, 0), chan(gm, 0), chan(bm, 0),
                        chan(am if pf_flags & DDPF_ALPHAPIXELS else 0, 255)], -1)
        return out.astype(np.uint8)
    raise ValueError("this kind of DDS file is not supported (save as DXT1, DXT3, DXT5 or 32-bit)")
