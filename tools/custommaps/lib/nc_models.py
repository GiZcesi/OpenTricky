"""Prop models straight from a Slopesmith export (Models.json + Meshes/*.obj) to the Xbox model format
(the blob layout xbdwriter.build_models writes), with no PS2 step.

Geometry as Snowknife builds it (SSX-Library, GPL-3), checked against its PS2 models: positions and
normals as in the OBJ, texture coordinates (u, 1 - v). The PS2 stores positions as 16-bit fractions of
the model's scale; here they stay floats. Model header: material block = the model's index, Unknown3 and
AnimTime from Models.json, scale = the largest |coordinate| per axis (1 where 0); one object header
(parent, mesh offsets, animation, matrix); per object a mesh block with the vertices' bounding box.
"""
import struct, numpy as np


def load_obj(path):
    V, T, N, F = [], [], [], []
    with open(path) as f:
        for line in f:
            s = line.split()
            if not s:
                continue
            if s[0] == 'v':
                V.append((float(s[1]), float(s[2]), float(s[3])))
            elif s[0] == 'vt':
                T.append((float(s[1]), float(s[2])))
            elif s[0] == 'vn':
                N.append((float(s[1]), float(s[2]), float(s[3])))
            elif s[0] == 'f':
                face = []
                for q in s[1:]:
                    parts = q.split('/')
                    vi = int(parts[0]) - 1
                    ti = int(parts[1]) - 1 if len(parts) > 1 and parts[1] else -1
                    ni = int(parts[2]) - 1 if len(parts) > 2 and parts[2] else -1
                    face.append((vi, ti, ni))
                for k in range(1, len(face) - 1):             # fan any polygon into triangles
                    F.append((face[0], face[k], face[k + 1]))
    return V, T, N, F


def _join(strips):
    """Strips -> one strip joined with degenerate triangles (as xbdwriter._join)."""
    out = []
    for s in strips:
        if len(s) < 3:
            continue
        if out:
            out += [out[-1], s[0]] if len(out) % 2 == 0 else [out[-1], out[-1], s[0]]
        out += list(s)
    return out


class Verts:
    """The course's shared prop vertex list (Xbox section B): 8 floats, deduplicated."""
    def __init__(self, existing=None):
        self.list = list(existing or [])
        self.index = {k: i for i, k in enumerate(self.list)}

    def add(self, p, n, uv):
        nl = float(np.linalg.norm(n))
        if nl > 0:
            n = (n[0] / nl, n[1] / nl, n[2] / nl)
        k = struct.pack('<8f', *p, *n, *uv)
        if k not in self.index:
            self.index[k] = len(self.list)
            self.list.append(k)
        return self.index[k]


def _mesh_indices(obj, verts):
    V, T, N, F = obj
    strips = []
    for tri in F:
        ids = []
        for vi, ti, ni in tri:
            p = V[vi]
            uv = (T[ti][0], 1.0 - T[ti][1]) if ti >= 0 else (0.0, 0.0)
            n = N[ni] if ni >= 0 else (0.0, 0.0, 1.0)
            ids.append(verts.add(p, n, uv))
        strips.append(ids)
    return _join(strips)


def _matrix(ob):
    """64 bytes: scale x rotation (quaternion x, y, z, w), translation in the last row (row vectors)."""
    f = np.float32
    sx, sy, sz = [f(v) for v in (ob.get('Scale') or (1, 1, 1))]
    x, y, z, w = [f(v) for v in (ob.get('Rotation') or (0, 0, 0, 1))]
    one, two = f(1), f(2)
    R = [[one - two * (y * y + z * z), two * (x * y + z * w), two * (x * z - y * w)],
         [two * (x * y - z * w), one - two * (x * x + z * z), two * (y * z + x * w)],
         [two * (x * z + y * w), two * (y * z - x * w), one - two * (x * x + y * y)]]
    S = (sx, sy, sz)
    M = [[f(S[i] * R[i][j]) for j in range(3)] + [f(0)] for i in range(3)]
    tx, ty, tz = [f(v) for v in (ob.get('Position') or (0, 0, 0))]
    M.append([tx, ty, tz, f(1)])
    return struct.pack('<16f', *[float(v) for row in M for v in row])


def _animation(a):
    """An object's animation as the game reads it: six floats, the action bits, the entry count, the
    table's offset (36), a table of entry offsets, then per entry its count, 8 and six floats each."""
    ents = a.get('AnimationEntries') or []
    head = struct.pack('<6f3i', *[float(a.get(f'U{i}', 0)) for i in range(1, 7)], int(a.get('AnimationAction', 0)), len(ents), 36)
    pos = 36 + 4 * len(ents)
    offs, body = [], b''
    for e in ents:
        maths = e.get('AnimationMaths') or []
        offs.append(pos + len(body))
        body += struct.pack('<2i', len(maths), 8)
        for m in maths:
            body += struct.pack('<6f', *[float(m.get(f'Value{i}', 0)) for i in range(1, 7)])
    return head + struct.pack(f'<{len(offs)}i', *offs) + body


def model_blob(model, material_block, read_obj, verts):
    """model: one entry of Models.json; material_block: its index in the material-block table;
    read_obj(MeshPath) -> load_obj result. Returns the Xbox model blob (layout as xbdwriter.build_models:
    header, object headers, matrices 16-aligned, mesh blocks, animations, length padded to 16)."""
    objs = model['ModelObjects']
    nobj = len(objs)
    blocks, entries_total, idx_total, allp_model = {}, 0, 0, []
    slot = -1   # index into the model's material block, counted across all objects
    for j, ob in enumerate(objs):
        if not ob.get('MeshData'):
            continue
        ents, allp = [], []
        for md in ob['MeshData']:
            slot += 1
            obj = read_obj(md['MeshPath'])
            allp += obj[0]
            idx = _mesh_indices(obj, verts)
            if len(idx) >= 65536:
                raise ValueError('mesh too large: ' + md['MeshPath'])
            ents.append(struct.pack('<3IHH', 16 + 2 * len(idx), slot, 12, 1, len(idx)) + struct.pack(f'<{len(idx)}H', *idx))
            idx_total += len(idx)
        allp_model += allp
        P = np.array(allp, np.float32) if allp else np.zeros((1, 3), np.float32)
        lo, hi = P.min(0), P.max(0)
        mc = len(ents); entries_total += mc
        tbl, pos = b'', 44 + 4 * mc
        for k, en in enumerate(ents):
            tbl += struct.pack('<I', pos - (44 + 4 * k)); pos += len(en)
        body = struct.pack('<6f4I', *map(float, lo), *map(float, hi), int(ob.get('Flags', 0)), mc, 0, 44) + tbl + b''.join(ents)
        blocks[j] = struct.pack('<I', 4 + len(body)) + body
    pos = 60 + 24 * nobj
    mats = [j for j, ob in enumerate(objs) if ob.get('IncludeMatrix')]
    mpos = {}
    if mats:
        pos = -(-pos // 16) * 16
        for j in mats:
            mpos[j] = pos; pos += 64
    bpos = {}
    for j in sorted(blocks):
        bpos[j] = pos; pos += len(blocks[j])
    apos, adata = {}, {}
    for j, ob in enumerate(objs):
        if ob.get('IncludeAnimation') and ob.get('Animation'):
            adata[j] = _animation(ob['Animation']); apos[j] = pos; pos += len(adata[j])
    L = -(-pos // 16) * 16
    out = bytearray(L)
    P = np.array(allp_model, np.float32) if allp_model else np.zeros((1, 3), np.float32)
    scale = [float(v) if v else 1.0 for v in np.abs(P).max(0)]
    struct.pack_into('<5I', out, 0, L, nobj, 60, material_block, 0)
    struct.pack_into('<I', out, 20, int(model.get('Unknown3', 0)))
    struct.pack_into('<f', out, 24, float(model.get('AnimTime', 0)))
    struct.pack_into('<3f', out, 28, *scale)
    struct.pack_into('<5I', out, 40, 0, 0, entries_total, idx_total, max(2 * (entries_total - 1), 0))
    for j, ob in enumerate(objs):
        at = 60 + 24 * j
        mesh = bpos[j] - at if j in bpos else 0
        struct.pack_into('<6i', out, at, int(ob.get('ParentID', -1)), mesh, mesh, mesh,
                         apos[j] - at if j in apos else 0, mpos[j] - at if j in mpos else -1)
        if j in mpos:
            out[mpos[j]:mpos[j] + 64] = _matrix(ob)
        if j in bpos:
            out[bpos[j]:bpos[j] + len(blocks[j])] = blocks[j]
        if j in apos:
            out[apos[j]:apos[j] + len(adata[j])] = adata[j]
    return bytes(out)
