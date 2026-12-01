"""Assemble the Xbox course file (.xbd) for a custom map straight from a Slopesmith export, on top of the
retail Garibaldi Xbox file. No PS2 data is involved.

Layout of the result (same as Snowknife's PS2 build of the same export, converted):
  patches      the export's terrain only
  instances    Garibaldi's 3393 (kept so every index still resolves; their models are emptied, their boxes
               zeroed, the start-area markers moved to the export's race line) + the export's
  models       Garibaldi's 648 (emptied except the two start-area models) + the export's
  materials    Garibaldi's 125 + the export's + one grey material for untextured meshes
  lights, splines, segments: the export's only
"""
import struct, json, os, numpy as np
import nc_ltg, nc_xbd, nc_texslots, nc_materials, nc_splines, nc_hash, nc_patches, nc_instances, nc_models
from xbdwriter import (PBD, PBD_MAGIC, XBD_MAGIC, Layout, build_patches, convert_instances, convert_lights,
                       convert_segments, light_order, check_xbd, need)
from palette import direction_palette

KEEP_MODELS=(31,264)            # Garibaldi's start-area models (Mdl_StageArea_*): the engine places riders from them
STAGE_PREFIX='Mdl_StageArea_'
# The most common baked ambient colour of Garibaldi's props (PS2 values, 2,831 of its 3,393 instances). The prop
# lighting rule (xbdwriter.instance_lighting) measures every prop against the course's base ambient; a custom
# course built on Garibaldi keeps Garibaldi's, exactly as the Snowknife route does.
GARI_BASE_AMBIENT=(36.403202056884766,62.668800354003906,76.80000305175781)

def mini_pbd(sections,counts):
    """A PS2-layout file holding only the given sections, so xbdwriter's PS2->Xbox record conversions can run
    on records we built ourselves. sections: name -> bytes; counts: name -> count."""
    order=['start','patch','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr','pmodel','o30','o31','hash','mesh']
    cnt=['start','patch','inst','pinst','mat','mblk','light','spl','seg','flip','model','pmodel','tex','c14','c15']
    body=bytearray(); off={}
    for k in order:
        if k in sections and sections[k]:
            while (136+len(body))%16: body+=b'\0'
            off[k]=136+len(body); body+=sections[k]
    H=[0]*34
    for i,k in enumerate(cnt): H[1+i]=counts.get(k,0)
    for i,k in enumerate(order): H[16+i]=off.get(k,0)
    return PBD(PBD_MAGIC+struct.pack('<33I',*H[1:])+bytes(body))

# ------------------------------------------------------------------ retail pieces, straight from the Xbox file
def retail_vertices(x):
    o=x.off['secB']; n=struct.unpack_from('<I',x.d,o)[0]
    return [x.d[o+12+32*i:o+44+32*i] for i in range(n)]

def retail_model(x,i):
    p=struct.unpack_from('<I',x.d,x.off['mptr']+4*i)[0]; o=x.off['model']+p
    return x.d[o:o+struct.unpack_from('<I',x.d,o)[0]]

def empty_model(x,i):
    """What Snowknife's pruning leaves: no objects; Unknown3/AnimTime kept, scale 1."""
    w5,w6=struct.unpack_from('<2I',retail_model(x,i),20)
    return struct.pack('<15I',64,0,60,i,0,w5,w6,*[0x3F800000]*3,0,0,0,0,0)+bytes(4)

def remap_model(blob,rverts,verts):
    """A retail Xbox model blob with its vertex indices moved from the retail vertex list to ours."""
    b=bytearray(blob); nobj=struct.unpack_from('<I',b,4)[0]
    for j in range(nobj):
        at=60+24*j; mesh=struct.unpack_from('<i',b,at+4)[0]
        if mesh<=0: continue
        blk=at+mesh; mc=struct.unpack_from('<I',b,blk+32)[0]
        for k in range(mc):
            e=blk+44+4*k+struct.unpack_from('<I',b,blk+44+4*k)[0]; n=struct.unpack_from('<H',b,e+14)[0]
            idx=struct.unpack_from(f'<{n}H',b,e+16)
            new=[]
            for q in idx:
                key=rverts[q]
                if key not in verts.index: verts.index[key]=len(verts.list); verts.list.append(key)
                new.append(verts.index[key])
            struct.pack_into(f'<{n}H',b,e+16,*new)
    return bytes(b)

def retail_instances(x,race_line,keep_models):
    """Garibaldi's instance records (Xbox, 144 bytes): bounding boxes zeroed where the model was emptied (nothing
    to draw), the start-area markers moved onto the export's race line."""
    o=x.off['inst']; out=[]
    for i in range(x.n['inst']):
        r=bytearray(x.d[o+144*i:o+144*i+144]); mid=struct.unpack_from('<i',r,64)[0]
        if mid not in keep_models: r[76:100]=bytes(24)
        struct.pack_into('<2i',r,124,-1,-1)      # light slots index Garibaldi's 942 lights; ours has the export's
        out.append(r)
    return out

def stage_area_indices(x,keep_models):
    o=x.off['inst']; return [i for i in range(x.n['inst']) if struct.unpack_from('<i',x.d,o+144*i+64)[0] in keep_models]

def relocate_xbox(rec,race_line):
    """nc_instances.relocate_stage_area on an Xbox record: same matrix (0..64), box at 76..100."""
    ps2=bytearray(256); ps2[:64]=rec[:64]; ps2[204:228]=rec[76:100]
    new=nc_instances.relocate_stage_area(bytes(ps2),race_line)
    r=bytearray(rec); r[:64]=new[:64]; r[76:100]=new[204:228]; return bytes(r)

# ------------------------------------------------------------------ export pieces
def model_points(model,read_obj):
    pts=[]
    for ob in model['ModelObjects']:
        P=[p for md in ob.get('MeshData') or [] for p in read_obj(md['MeshPath'])[0]]
        if not P: continue
        P=np.array(P,np.float32)
        if ob.get('IncludeMatrix'):
            M=np.frombuffer(nc_models._matrix(ob),'<f4').reshape(4,4)
            P=(np.c_[P,np.ones(len(P),np.float32)]@M)[:,:3]
        pts.append(P)
    return np.concatenate(pts) if pts else np.zeros((1,3),np.float32)

def load_export(e):
    J=lambda n,k:json.load(open(os.path.join(e,n)))[k]
    try:
        splines=J('Splines.json','Splines')
    except FileNotFoundError:
        splines=[]
    return dict(patches=J('Patches.json','Patches'),instances=J('Instances.json','Instances'),models=J('Models.json','Models'),
                materials=J('Materials.json','Materials'),lights=J('Lights.json','Lights'),splines=splines,
                race=J('SOP.json','RaceLines')[0] if os.path.exists(os.path.join(e,'SOP.json')) else None)

def build_xbd(export_dir,retail_xbd,retail_ltg,n_lightmaps,report=None):
    """-> (Xbox .xbd bytes, PS2-layout .ltg bytes, light order). The Xbox .ltg is build_course.convert_ltg(ltg, order)."""
    rep=report if report is not None else {}
    X=load_export(export_dir); x=nc_xbd.XBD(retail_xbd)
    nm=x.n['model']; ni=x.n['inst']
    cache={}
    def ro(mp):
        if mp not in cache: cache[mp]=nc_models.load_obj(os.path.join(export_dir,'Meshes',mp))
        return cache[mp]
    untextured=any(md['MaterialID']<0 for m in X['models'] for o in m['ModelObjects'] for md in o.get('MeshData') or [])

    # textures, materials
    lookup,slots,n_tex=nc_texslots.assign(x,X['patches'],X['materials'],untextured); rep['textures']=n_tex
    mat,flip,n_mat,n_flip,mbase=nc_materials.build(x,X['materials'],lookup,untextured,nc_texslots.UNTEXTURED)
    mblk,n_mblk=nc_materials.blocks_section(x,set(KEEP_MODELS),X['models'],mbase,len(X['materials']))

    # models + shared vertices
    verts=nc_models.Verts(); rverts=retail_vertices(x); blobs=[]
    for i in range(nm): blobs.append(remap_model(retail_model(x,i),rverts,verts) if i in KEEP_MODELS else empty_model(x,i))
    for k,m in enumerate(X['models']): blobs.append(nc_models.model_blob(m,nm+k,ro,verts))
    need(len(verts.list)<65536,f'{len(verts.list)} prop vertices: Xbox indices are 16-bit')
    table=[]; pos=0
    for b in blobs: table.append(pos); pos+=len(b)
    mptr=struct.pack(f'<{len(blobs)}I',*table); models=b''.join(blobs)
    secB=struct.pack('<3I',len(verts.list),0,0)+b''.join(verts.list)

    # lights, splines, segments (PS2 records -> Xbox)
    lights_ps2=b''.join(nc_splines.light_record(L) for L in X['lights'])
    spl,seg,n_spl,n_seg=nc_splines.build(X['splines'])

    # export instances: PS2 records, then the PS2->Xbox lighting conversion
    recs=[nc_instances.instance_record(I,nm,model_points(X['models'][I['ModelID']],ro)) for I in X['instances']]
    if X['race']:   # the export's start marker goes onto its own race line (Garibaldi's two markers stay put)
        recs=[nc_instances.relocate_stage_area(r,X['race']) if (I.get('Hash',0)&0xFFFFFFFF)==nc_instances.STAGE_AREA_START_HASH else r
              for r,I in zip(recs,X['instances'])]
    inst_ps2=b''.join(recs)
    mp=mini_pbd(dict(inst=inst_ps2,light=lights_ps2),dict(inst=len(X['instances']),light=len(X['lights'])))
    order=light_order(mp)
    slope=any(struct.unpack_from('<f',lights_ps2,92*i+84)[0]==0.0 for i in range(len(X['lights'])))
    slots_mode='ps2+strongest' if slope else 'ps2'
    inst_x=convert_instances(mp,'derived',1.0,order,slots_mode,GARI_BASE_AMBIENT)
    retail=retail_instances(x,X['race'],set(KEEP_MODELS))
    inst=b''.join(bytes(r) for r in retail)+inst_x
    lights_x=convert_lights(mp,1.0,False,order)
    rep['light_order']=order; rep['light_slots']=slots_mode

    # world grid (.ltg): Garibaldi's list layers from the retail grid; its ordinary scenery delisted (state -1),
    # its gems kept; every export prop on the common layer (state 0), as Snowknife's build does
    pbase=[nc_patches.patch_record(p,lookup(p.get('TexturePath'))) for p in X['patches']]
    f32=np.float32; B=lambda b,o:(np.array(struct.unpack_from('<3f',b,o),f32),np.array(struct.unpack_from('<3f',b,o+12),f32))
    tstate=nc_ltg.read_states(retail_ltg)
    g_inst=[(*B(r,76),(lambda s:-1 if s==0 else s)(tstate.get(i,-1))) for i,r in enumerate(retail)]
    e_inst=[(*B(inst_ps2,256*k+204),0) for k in range(len(X['instances']))]
    ltg=nc_ltg.regenerate(retail_ltg[:2]+b'\x1b'+retail_ltg[3:4],[B(r,336) for r in pbase],g_inst+e_inst,
        [B(seg,128*k+92) for k in range(n_seg)],
        [(struct.unpack_from('<I',lights_ps2,92*k)[0],*B(lights_ps2,92*k+52),np.array(struct.unpack_from('<3f',lights_ps2,92*k+40),f32)) for k in range(len(X['lights']))],
        [B(x.d,x.off['pinst']+112*k+68) for k in range(x.n['pinst'])])
    ltg_bytes=ltg

    # terrain
    pp=mini_pbd(dict(patch=b''.join(pbase)),dict(patch=len(pbase)))
    tex_ids=sorted({struct.unpack_from('<h',r,432)[0] for r in pbase}); bump_rank={t:k for k,t in enumerate(tex_ids)}
    pal=direction_palette()
    patches,secA,gstats=build_patches(pp,ltg_bytes,pal,bump_rank,n_tex,n_lightmaps)
    rep['terrain_textures']=tex_ids; rep['grid_stats']=gstats

    hashb=nc_hash.build(x,X['instances'],X['lights'],ni)
    pinst=x.d[x.off['pinst']:x.off['pinst']+112*x.n['pinst']]
    pmptr=x.d[x.off['pmptr']:x.off['pmptr']+4*x.n['pmodel']]
    pm_end=x.off['pmodel']+sum(struct.unpack_from('<I',x.d,x.off['pmodel']+struct.unpack_from('<I',pmptr,4*i)[0])[0] for i in range(x.n['pmodel']))
    pmodels=x.d[x.off['pmodel']:pm_end]

    Lo=Layout(156)
    Lo.put('patch',patches,16); Lo.put('secA',secA); Lo.put('secB',secB)
    Lo.put('inst',inst,16); Lo.put('pinst',pinst); Lo.put('mat',mat); Lo.put('mblk',mblk)
    Lo.put('light',lights_x); Lo.put('spl',spl); Lo.put('seg',convert_segments(mini_pbd(dict(seg=seg),dict(seg=n_seg))))
    Lo.put('flip',flip); Lo.put('mptr',mptr); Lo.put('model',models,16)
    Lo.put('pmptr',pmptr,16); Lo.put('pmodel',pmodels,16); Lo.put('hash',hashb); Lo.put('pal',pal.tobytes())
    W=Lo.where
    counts=[0,len(pbase),1,1,ni+len(X['instances']),x.n['pinst'],n_mat,n_mblk,len(X['lights']),n_spl,n_seg,n_flip,
            len(blobs),x.n['pmodel'],n_tex,0,0,len(pal),0]
    offs=[W[k] for k in ['patch','secA','secB','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr','pmodel']]+[0,0,W['hash'],W['pal']]
    out=Lo.assemble(XBD_MAGIC+struct.pack('<19I19I',*counts,*offs)); check_xbd(out)
    rep['size']=len(out); rep['vertices']=len(verts.list)
    return out,ltg,order
