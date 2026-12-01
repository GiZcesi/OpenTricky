"""Whole custom course (.big) from a Slopesmith export and the player's own Xbox game files. No PS2 data.
    build_big(export_dir, xbox_models_dir, stem='custom') -> (big bytes, report)
xbox_source: the player's SSX Tricky Xbox disc image (.iso, read only), a folder of the game's extracted files,
or a folder holding the course archives themselves (gari.big, plus the sky's course, e.g. snow.big)."""
import os, json, struct, time, numpy as np
import nc_course, nc_ssfgen, nc_paths, nc_adl, nc_xbd, nc_hash, nc_texslots, nc_textures
from mapfile import map_instances
from shpx import write_bank
from shape import bank
from ssfconv import convert_ssf, sanitize_collision, sanitize_object_properties, retarget_instance_effects
from texconv import lightmap_usage
from big import entries
from refpack import unpack

ORDER=['_sky.xsh','_L.xsh','.xbd','_sky.xbd','.ltg','.map','_sky.map','.xsf','.aip','.sop','.adl','.xsh','_B.xsh']
LTG_XBOX_VERSION=0x1E
DONOR='gari'

class CourseFiles:
    """The game's course archives, from the disc image, an extracted game folder or a folder of .big files."""
    def __init__(s,src):
        s.dir=None; s.disc=None
        if os.path.isdir(src) and os.path.isfile(os.path.join(src,DONOR+'.big')): s.dir=src
        else:
            from gamedisc import GameDisc
            s.disc=GameDisc(src)
            if not s.disc.exists(f'data/models/{DONOR}.big'): raise ValueError(f'no data/models/{DONOR}.big in {src}')
    def has(s,stem):
        return os.path.isfile(os.path.join(s.dir,stem+'.big')) if s.dir else s.disc.exists(f'data/models/{stem}.big')
    def read(s,stem):
        if s.dir: return open(os.path.join(s.dir,stem+'.big'),'rb').read()
        return s.disc.read(f'data/models/{stem}.big')

def big_members(path_or_bytes):
    d=open(path_or_bytes,'rb').read() if isinstance(path_or_bytes,str) else path_or_bytes; out={}
    for n,o,s in entries(d)[1]:
        b=d[o:o+s]; out[n.split('/')[-1].lower()]=unpack(b) if b[:2] in (b'\x10\xfb',b'\x11\xfb',b'\x90\xfb') else b
    return out

def convert_ltg(d,order):
    import sys; sys.path.insert(0,os.path.join(os.path.dirname(__file__),'..','converter'))
    from build_course import convert_ltg as cl
    return cl(d,order)

def grey_page():
    a=np.zeros((16,16,4),np.uint8); a[...,:3]=153; a[...,3]=255; return a

def missing_texture_page():
    """Match Slopesmith's 64-pixel missing-texture checker."""
    squares = np.arange(64) // 8
    pink = (squares[:, None] + squares[None, :]) % 2 != 0
    page = np.full((64, 64, 4), (25, 0, 25, 255), dtype=np.uint8)
    page[pink] = (255, 0, 255, 255)
    return page


def build_big(export_dir,xbox_source,stem='custom',report=None):
    t0=time.time(); rep=report if report is not None else {}
    E=lambda n:os.path.join(export_dir,n)
    src_files=CourseFiles(xbox_source); G=big_members(src_files.read(DONOR)); g=lambda s:G[DONOR+s]
    # main course file + world grid
    xbd,ltg_ps2,order=nc_course.build_xbd(export_dir,g('.xbd'),g('.ltg'),len([f for f in os.listdir(E('Lightmaps')) if f.lower().endswith('.png')]),rep)
    out={'.xbd':xbd,'.ltg':convert_ltg(ltg_ps2,order),'.map':g('.map')}
    # course logic
    models=json.load(open(E('Models.json')))['Models']; materials=json.load(open(E('Materials.json')))['Materials']
    ssf,info=nc_ssfgen.build(export_dir,g('.xsf'),g('.map'),models,materials); rep['logic']=info
    xsf,nfix=sanitize_collision(convert_ssf(ssf,g('.xsf')[8:12])); xsf,nop=sanitize_object_properties(xsf)
    if info.get('start_lights'): xsf,nsl=retarget_instance_effects(xsf,*info['start_lights']); rep['start_lights_retargeted']=nsl
    out['.xsf']=xsf; rep['collision_faces_fixed']=nfix; rep['physics_props_fixed']=nop
    # paths, sounds
    aip=json.load(open(E('AIP.json')))
    out['.aip']=nc_paths.write(aip)
    out['.sop']=nc_paths.write(json.load(open(E('SOP.json'))) if os.path.exists(E('SOP.json')) else aip)
    x=nc_xbd.XBD(g('.xbd')); hs=dict((u,h) for h,u in nc_hash.retail_instance_hashes(x))
    out['.adl']=nc_adl.build(g('.adl'),[hs[i] for i in range(x.n['inst'])],map_instances(g('.map')),json.load(open(E('Instances.json')))['Instances'])
    # textures
    patches=json.load(open(E('Patches.json')))['Patches']
    untextured=any(md['MaterialID']<0 for m in models for o in m['ModelObjects'] for md in o.get('MeshData') or [])
    lookup,slots,n_tex=nc_texslots.assign(x,patches,materials,untextured)
    alpha=json.load(open(E('TextureAlpha.overrides.json'))) if os.path.exists(E('TextureAlpha.overrides.json')) else {}
    retail=nc_textures.xsh_entries(g('.xsh')); entries_=list(retail)+[None]*(n_tex-len(retail)); by_slot={}
    for name,s in slots.items():
        try:
            img=grey_page() if name==nc_texslots.UNTEXTURED else nc_textures.load_png(
                E(os.path.join('Textures',name)),alpha.get(name))
        except FileNotFoundError:
            print(f'warning: export is missing Textures/{name}; using the missing-texture checker')
            img=missing_texture_page()
        by_slot[s]=img; entries_[s]=nc_textures.colour_entry(img)
    out['.xsh']=write_bank(stem,b'G295',entries_)
    terrain=sorted({lookup(p.get('TexturePath')) for p in patches})
    out['_B.xsh']=write_bank(stem[:6]+'_B',b'G295',[nc_textures.bump_entry_rgba(by_slot[t]) for t in terrain])
    lm=sorted(f for f in os.listdir(E('Lightmaps')) if f.lower().endswith('.png'))
    usage=lightmap_usage([(tuple(p['LightMapPoint']),p.get('LightmapID',0)) for p in patches],len(lm))
    out['_L.xsh']=write_bank(stem[:6]+'_L',b'G278',[nc_textures.lightmap_entry_png(nc_textures.load_png(E(os.path.join('Lightmaps',f))),usage[i]) for i,f in enumerate(lm)])
    # sky: the course the export names
    sky=json.load(open(E('Skybox/Sky.json'))) if os.path.exists(E('Skybox/Sky.json')) else {'Level':DONOR}
    src=(sky.get('Level') or DONOR).lower()
    if src!=DONOR and not src_files.has(src):
        print(f'note: {src}.big (the course the sky comes from) not found; using the Garibaldi sky'); src=DONOR
    S=G if src==DONOR else big_members(src_files.read(src))
    for suf in ('_sky.xbd','_sky.xsh','_sky.map'): out[suf]=S[src+suf]
    rep['sky']=src
    import sys; sys.path.insert(0,os.path.join(os.path.dirname(__file__),'..','converter'))
    from build_course import write_big
    members=[(f'data/models/{(stem[:6] if k in ("_L.xsh","_B.xsh") else stem)}{k}',out[k]) for k in ORDER]
    big=write_big(members); rep['seconds']=round(time.time()-t0,1)
    return big,dict(members)
