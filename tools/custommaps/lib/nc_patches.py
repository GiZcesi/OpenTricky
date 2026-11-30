"""Terrain patches straight from a Slopesmith export's Patches.json, as the PS2 course's 448-byte
patch records (the form xbdwriter converts to Xbox).

Same result as Snowknife's PS2 build (SSX-Library, TrickyLevelInterface / BezierUtil / PBDHandler,
GPL-3): the 16 Bezier control points are turned into the game's processed (power-basis) form,
float32 throughout as there.
"""
import struct, numpy as np

f32 = np.float32


def _processed(raw):
    """raw: (16,3) float32 control points, row-major (4 rows of 4). Returns the 16 processed points."""
    R = [np.asarray(p, f32) for p in raw]
    M = [None] * 16
    P = [None] * 16
    three = f32(3)
    for r in (0, 4, 8, 12):                           # along each row
        M[r] = R[r]
        M[r + 1] = (R[r + 1] - R[r]) * three
        M[r + 2] = (R[r + 2] - R[r + 1]) * three - M[r + 1]
        M[r + 3] = R[r + 3] - M[r + 2] - M[r + 1] - M[r]
    for c in range(4):                                # then down each column
        P[c] = M[c]
        P[4 + c] = (M[4 + c] - M[c]) * three
        P[8 + c] = (M[8 + c] - M[4 + c]) * three - P[4 + c]
        P[12 + c] = M[12 + c] - P[8 + c] - P[4 + c] - P[c]
    return P


def patch_record(p, texture, unused_tail=(0, 0)):
    """p: one entry of Patches.json; texture: its texture index. -> 448 bytes."""
    raw = np.asarray(p['Points'], f32).reshape(16, 3)
    P = _processed(raw)
    v4 = lambda a, w=1.0: struct.pack('<4f', float(a[0]), float(a[1]), float(a[2]), w)
    out = bytearray()
    out += struct.pack('<4f', *[float(f32(x)) for x in p['LightMapPoint']])
    for u, v in p['UVPoints']:
        out += struct.pack('<4f', float(f32(u)), float(f32(v)), 1.0, 1.0)
    for i in (15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0):   # R4C4 .. R1C1
        out += v4(P[i])
    lo = raw.min(0); hi = raw.max(0)
    out += struct.pack('<3f', *map(float, lo)) + struct.pack('<3f', *map(float, hi))
    for i in (0, 12, 3, 15):                          # the four corners
        out += v4(raw[i])
    out += struct.pack('<i', int(p['SurfaceType']))
    out += struct.pack('<hhhhhh', 0x29, -32768 if p.get('TrickOnlyPatch') else 0, texture,
                       int(p['LightmapID']), -1, -1)
    out += struct.pack('<II', *unused_tail)
    assert len(out) == 448, len(out)
    return bytes(out)
