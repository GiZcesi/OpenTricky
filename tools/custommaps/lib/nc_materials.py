"""Materials, flipbooks and material blocks for a custom course (Xbox records = PS2 records, 72 bytes).
Retail Garibaldi materials/flipbooks stay first (they serve the retail models kept for the start area);
the export's materials follow, then one untextured grey material for meshes with MaterialID -1."""
import struct
TAIL=bytes.fromhex('ffffffff0000000000000000000000000000803f0600000072d6e147')+bytes(32)  # words 1..15, same on every authored material
UNTEXTURED_INT18=86024

def material_record(tex,int18,flip_id):
    return struct.pack('<hh',tex,-1)+TAIL+struct.pack('<Ihh',int18&0xFFFFFFFF,flip_id,0 if flip_id>=0 else -1)

def build(xbd,materials,lookup,any_untextured,untextured_name):
    """-> (material bytes, flipbook bytes, n_materials, n_flipbooks, base) ; base = index of export material 0."""
    recs=list(xbd.materials()); flips=[struct.pack(f'<I{len(f)}I',len(f),*f) for f in xbd.flipbooks()]
    base=len(recs)
    for m in materials:
        frames=m.get('TextureFlipbook') or []
        fid=-1
        if frames:
            fid=len(flips); ids=[lookup(f) for f in frames]; flips.append(struct.pack(f'<I{len(ids)}I',len(ids),*ids))
        recs.append(material_record(lookup(m.get('TexturePath')),m.get('UnknownInt18',0),fid))
    if any_untextured: recs.append(material_record(lookup(untextured_name),UNTEXTURED_INT18,-1))
    return b''.join(recs),b''.join(flips),len(recs),len(flips),base

def mesh_material(mid,base,n_export):
    return base+mid if mid>=0 else base+n_export   # -1: the untextured material after the export's

def material_block(model,base,n_export):
    ids=[mesh_material(md['MaterialID'],base,n_export) for o in model['ModelObjects'] for md in o['MeshData']]
    return ids

def blocks_section(xbd,keep,models,base,n_export):
    """Material-block table: retail models keep their block only if kept (the start-area models), others get an
    empty block (their model is emptied too); then one block per export model."""
    out=[]
    for i,b in enumerate(xbd.material_blocks()):
        b=b if i in keep else []
        out.append(struct.pack(f'<I{len(b)}I',len(b),*b))
    for m in models:
        b=material_block(m,base,n_export); out.append(struct.pack(f'<I{len(b)}I',len(b),*b))
    return b''.join(out),len(out)
