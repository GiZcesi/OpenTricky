"""Placed objects and materials straight from a Slopesmith export, as the PS2 course's records (the form
xbdwriter converts to Xbox): Instances.json -> 256-byte instance records, Materials.json -> 72-byte
material records and the material-block lists. As Snowknife builds them (SSX-Library, GPL-3), checked
against its PS2 course:

instance: transform (scale x rotation, position in the last row), the three light directions and the
ambient vector stored transposed (as a 4x4's columns), the four light colours as rows, model index (+ the
template's model count), previous / next instance, the world bounding box of the model's vertices,
UnknownInt26..28, the model index again, UnknownInt30..32.
"""
import struct, numpy as np

f32 = np.float32


def transform(loc, rot, scl):
    """4x4 (row vectors): scale x rotation (quaternion x, y, z, w), translation in the last row."""
    x, y, z, w = [f32(v) for v in rot]
    one, two = f32(1), f32(2)
    R = [[one - two * (y * y + z * z), two * (x * y + z * w), two * (x * z - y * w)],
         [two * (x * y - z * w), one - two * (x * x + z * z), two * (y * z + x * w)],
         [two * (x * z + y * w), two * (y * z - x * w), one - two * (x * x + y * y)]]
    S = [f32(v) for v in scl]
    M = np.zeros((4, 4), f32)
    for i in range(3):
        for j in range(3):
            M[i, j] = f32(f32(S[i] * R[i][j]) + f32(0))       # a full 4x4 product: -0 becomes +0
    M[3, :3] = [f32(v) for v in loc]
    M[3, 3] = one
    return M


def world_box(M, verts):
    """verts: (n,3) model-space positions -> (lowest, highest) after the transform."""
    if verts is None or len(verts) == 0:
        p = M[3, :3].astype(float)
        return p, p
    V = np.asarray(verts, float)
    W = V @ M[:3, :3].astype(float) + M[3, :3].astype(float)
    return W.min(0), W.max(0)


def instance_record(inst, model_base, verts):
    """inst: one entry of Instances.json; model_base: index of its model 0 in the course's model table;
    verts: its model's vertices (for the bounding box)."""
    M = transform(inst['Location'], inst['Rotation'], inst['Scale'])
    vec = np.array([inst['LightVector1'], inst['LightVector2'], inst['LightVector3'], inst['AmbentLightVector']], f32).T
    col = np.array([inst['LightColour1'], inst['LightColour2'], inst['LightColour3'], inst['AmbentLightColour']], f32)
    lo, hi = world_box(M, verts)
    mid = model_base + int(inst['ModelID'])
    out = M.tobytes() + vec.astype(f32).tobytes() + col.tobytes()
    out += struct.pack('<3i', mid, int(inst.get('PrevInstance', -1)), int(inst.get('NextInstance', -1)))
    out += struct.pack('<6f', *map(float, lo), *map(float, hi))
    out += struct.pack('<7i', int(inst.get('UnknownInt26', 0)), int(inst.get('UnknownInt27', 0)), int(inst.get('UnknownInt28', 0)),
                       mid, int(inst.get('UnknownInt30', 0)), int(inst.get('UnknownInt31', 0)), int(inst.get('UnknownInt32', 0)))
    assert len(out) == 256, len(out)
    return out


STAGE_AREA_START_HASH = 0x0091F640
FORMATION_CENTRE = np.array([-8.261667, 42.926667, 280.648346], f32)   # the six-rider staging field, local to the marker


def relocate_stage_area(record, race_line):
    """As Snowknife: put the start-area marker's staging formation on the authored race line's start, facing
    along its first horizontal step (an untransformed marker faces -X), and carry its box along.
    record: 256-byte instance record; race_line: SOP.json RaceLines[0]. Returns the new record."""
    target = np.array(race_line['PathPos'][:3], f32)
    step = next((np.array(p[:3], f32) for p in race_line['PathPoints'] if p[0] * p[0] + p[1] * p[1] > 0.0001), None)
    if step is None:
        raise ValueError('race line has no horizontal first step')
    yaw = f32(np.arctan2(step[1], step[0]) - np.pi)
    c, s_ = f32(np.cos(yaw)), f32(np.sin(yaw))
    N = np.eye(4, dtype=f32)
    N[0, 0], N[0, 1], N[1, 0], N[1, 1] = c, s_, -s_, c
    N[3, :3] = target - FORMATION_CENTRE @ N[:3, :3]
    r = bytearray(record)
    old = np.frombuffer(bytes(r[:64]), '<f4').reshape(4, 4).astype(float)
    lo = np.array(struct.unpack_from('<3f', r, 0xCC)); hi = np.array(struct.unpack_from('<3f', r, 0xD8))
    r[:64] = N.astype('<f4').tobytes()
    try:
        inv = np.linalg.inv(old)
        C = np.array([[hi[0] if m & 1 else lo[0], hi[1] if m & 2 else lo[1], hi[2] if m & 4 else lo[2], 1] for m in range(8)])
        W = (C @ inv) @ N.astype(float)
        struct.pack_into('<3f', r, 0xCC, *W[:, :3].min(0)); struct.pack_into('<3f', r, 0xD8, *W[:, :3].max(0))
    except np.linalg.LinAlgError:
        pass
    return bytes(r)
