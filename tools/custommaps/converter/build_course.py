"""Build an Xbox SSX Tricky course archive (<stem>.big, c0fb + RefPack) from PS2 course files.

Input: a folder with the PS2 course members of one course (<src>.pbd, .ssh, _L.ssh, _sky.pbd, _sky.ssh, .ssf, .ltg,
.map, .aip, .sop, .adl), e.g. the `payload/course/data/models` folder of a Snowknife `repack --mod-manager` zip.
Output: <out_stem>.big ready for OpenTricky's data/models/, plus a JSON build report.
The retail Xbox disc is only read for one value (the .xsf header float, from --xsf-donor); it is never modified.

Usage: python3 build_course.py <ps2 folder> <src stem> <out stem> <out.big> --xsf-donor <retail .xsf> [--report r.json]
"""
import sys, os, struct, json, time, argparse
HERE=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,os.path.join(HERE,'..','lib'))
from xbdwriter import write_xbd
from texconv import convert_color_bank, convert_lightmap_bank, convert_bump_bank, lightmap_usage
from ssfconv import convert_ssf, sanitize_collision, sanitize_object_properties, retarget_instance_effects
from shape import bank
from refpack_c import compress
from refpack import unpack

LTG_XBOX_VERSION=0x1E
XBOX_MAP_HEADER=(b'\r\nColdFusion\r\nTGroup Version (0.21) Revision (30)\r\nPS2    Version (0.21) Revision (30)\r\n'
                 b'XBOX   Version (0.24) Revision (30)\r\nNGC    Version (0.22) Revision (30)\r\nCompiled (Oct 29 2001 :: 17:05:35)\r\n\r\n')
ORDER=['_sky.xsh','_L.xsh','.xbd','_sky.xbd','.ltg','.map','_sky.map','.xsf','.aip','.sop','.adl','.xsh','_B.xsh']

def convert_ltg(d,light_order=None):
    """version byte; if the .xbd lights were reordered, renumber the light and light-crossing index lists
    (main boxes and their nodes; layout as SSX-Library's LTGHandler)."""
    b=bytearray(d); assert b[2]==0x1B,f'unexpected .ltg version byte {b[2]:#x}'; b[2]=LTG_XBOX_VERSION
    if not light_order or light_order==list(range(len(light_order))): return bytes(b)
    new_of={old:new for new,old in enumerate(light_order)}
    pc,plc=struct.unpack_from('<II',b,44); nw=struct.unpack_from('<I',b,68)[0]; plo=struct.unpack_from('<I',b,76)[0]
    spots=set()
    for o in struct.unpack_from(f'<{pc*plc}I',b,plo):
        if not o: continue
        h=struct.unpack_from('<6h',b,o+36); mo=struct.unpack_from('<6I',b,o+60)
        for cnt,off in ((h[3],mo[3]),(h[4],mo[4])):
            spots.update(o+off+4*k for k in range(cnt))
        q=o+84
        for _ in range(nw*nw):
            n=struct.unpack_from('<8h',b,q+36); no=struct.unpack_from('<6I',b,q+52)
            for cnt,off in ((n[4],no[3]),(n[5],no[4])):
                spots.update(o+off+4*k for k in range(cnt))
            q+=76
    for p in spots:
        v=struct.unpack_from('<I',b,p)[0]; assert v in new_of,f'.ltg light index {v} out of range'
        struct.pack_into('<I',b,p,new_of[v])
    return bytes(b)
def convert_map(d):
    """.map files are EA tool listings; the game never loads them. Only the header revision block changes."""
    end=d.find(b'\r\n\r\n',d.find(b'Compiled'))+4
    if end<4: return d
    return XBOX_MAP_HEADER+d[end:]
def sky_map(stem):
    """generic sky listing (no PS2 source exists; not loaded by the game)."""
    t=XBOX_MAP_HEADER.decode()+'##\r\n\r\n## START [converted sky]\r\n\r\n##\r\n\r\n\r\n###\r\n### MAP FILE\r\n###\r\n\r\n###\r\n### MODELS BEGIN\r\n###\r\n'
    t+=f'{"Mdl_"+stem+"_skybox_01":<82}{0:<10}{1:<10}{0:<10}\r\n\r\n###\r\n### MODELS END\r\n###\r\n'
    return t.encode()

def start_lights_retarget(pbd,map_bytes):
    """Slopesmith keeps the course's original start-light prop but empties its model, and places the user's own
    start lights as a new prop. The race countdown (ssf function CountDownStart: flipbook frame effects on an
    instance, HideStartGate: hides it) still targets the original. Returns (old, new) instance indices, or None."""
    import tempfile
    from mapfile import map_models
    P=struct.unpack_from('<34I',pbd,0); ptrs=struct.unpack_from(f'<{P[11]}I',pbd,P[26])
    tf=tempfile.NamedTemporaryFile(delete=False,suffix='.map'); tf.write(map_bytes); tf.close()
    names=[m[0] for m in map_models(tf.name)]; os.unlink(tf.name)
    mats=[];q=P[21]
    for _ in range(P[6]): k=struct.unpack_from('<I',pbd,q)[0]; mats.append(k); q+=4+4*k
    lights=[]
    for i in range(P[3]):
        mid=struct.unpack_from('<I',pbd,P[18]+256*i+192)[0]
        if mid<len(names) and 'startlights' in names[mid].lower():
            blk=struct.unpack_from('<14I',pbd,P[27]+ptrs[mid])[3]
            lights.append((i,mats[blk] if blk<len(mats) else 0))
    empty=[i for i,k in lights if k==0]; real=[i for i,k in lights if k>0]
    return (empty[0],real[0]) if len(empty)==1 and len(real)==1 else None

def write_big(members):
    """members: list of (name, data). c0fb: u16 header size, u16 count, per entry 3-byte offset, 3-byte size, name\\0.
    Data 128-aligned, every member RefPack-compressed (as retail)."""
    comp=[(n,compress(d)) for n,d in members]
    hs=6+sum(7+len(n) for n,_ in comp); pos=-(-hs//128)*128; table=b''; blobs=bytearray(); offs=[]
    for n,c in comp:
        offs.append(pos); assert pos<1<<24 and len(c)<1<<24,'c0fb archive limited to 16 MB offsets'
        table+=pos.to_bytes(3,'big')+len(c).to_bytes(3,'big')+n.encode()+b'\0'; pos=-(-(pos+len(c))//128)*128
    out=bytearray(b'\xc0\xfb'+struct.pack('>HH',hs-4,len(comp))+table)   # retail header-size field = header length - 4 (all 12 retail archives)
    for (n,c),o in zip(comp,offs): out+=b'\0'*(o-len(out)); out+=c
    return bytes(out)

def build(src_dir,src,stem,xsf_donor,report,prop_lighting='derived',material_flags_fix=False,light_params_fix=False,light_slots='auto'):
    t0=time.time(); rd=lambda s: open(os.path.join(src_dir,src+s),'rb').read(); s6=stem[:6]; out={}
    pbd=rd('.pbd'); ltg=rd('.ltg'); main_ssh=rd('.ssh'); sky_ssh=rd('_sky.ssh'); L_ssh=rd('_L.ssh')
    n_light=len(bank(L_ssh)[2]); info={}
    out['.xbd']=write_xbd(pbd,ltg,n_tex=len(bank(main_ssh)[2]),n_lightmaps=n_light,report=info,prop_lighting=prop_lighting,material_flags_fix=material_flags_fix,light_params_fix=light_params_fix,light_slots=light_slots); report['xbd']={k:v for k,v in info.items()}
    info={}; out['_sky.xbd']=write_xbd(rd('_sky.pbd'),sky=True,n_tex=len(bank(sky_ssh)[2]),report=info); report['sky_xbd']=info
    po=struct.unpack_from('<I',pbd,0x44)[0]; n=struct.unpack_from('<I',pbd,8)[0]
    recs=[pbd[po+448*i:po+448*i+448] for i in range(n)]
    usage=lightmap_usage([(struct.unpack_from('<4f',r,0),struct.unpack_from('<h',r,434)[0]) for r in recs],n_light)
    out['.xsh']=convert_color_bank(main_ssh,stem,b'G295')
    out['_sky.xsh']=convert_color_bank(sky_ssh,stem+'_sky',b'G278',levels=1)
    out['_L.xsh']=convert_lightmap_bank(L_ssh,s6+'_L',usage)
    out['_B.xsh']=convert_bump_bank(main_ssh,set(report['xbd']['terrain_textures']),s6+'_B')
    xsf,nfix=sanitize_collision(convert_ssf(rd('.ssf'),open(xsf_donor,'rb').read()[8:12] if xsf_donor else None))
    xsf,nop=sanitize_object_properties(xsf)
    sl=start_lights_retarget(pbd,rd('.map'))
    if sl: xsf,nsl=retarget_instance_effects(xsf,*sl); report['start_lights_retargeted']=dict(old=sl[0],new=sl[1],effects=nsl)
    out['.xsf']=xsf; report['collision_faces_fixed']=nfix; report['physics_props_fixed']=nop
    out['.ltg']=convert_ltg(ltg,report['xbd'].get('light_order')); out['.map']=convert_map(rd('.map')); out['_sky.map']=sky_map(stem)
    for e in ('.aip','.sop','.adl'): out[e]=rd(e)
    members=[(f'data/models/{(s6 if k in ("_L.xsh","_B.xsh") else stem)}{k}',out[k]) for k in ORDER]
    big=write_big(members)
    from big import entries                                   # re-read the archive we just wrote
    _,ents=entries(big); assert [e[0] for e in ents]==[m[0] for m in members]
    for (nm,o,sz),(_,d) in zip(ents,members): assert unpack(big[o:o+sz])==d,f'{nm}: RefPack round trip failed'
    report['members']={nm:dict(size=len(d)) for nm,d in members}; report['big_size']=len(big); report['seconds']=round(time.time()-t0,1)
    return big,dict(members)

if __name__=='__main__':
    ap=argparse.ArgumentParser(); ap.add_argument('src_dir'); ap.add_argument('src'); ap.add_argument('stem'); ap.add_argument('out')
    ap.add_argument('--xsf-donor'); ap.add_argument('--report'); ap.add_argument('--members-dir'); ap.add_argument('--material-flags-fix',action='store_true'); ap.add_argument('--light-params-fix',action='store_true'); ap.add_argument('--light-slots',default='auto',choices=['auto','none','ps2','ps2+strongest']); ap.add_argument('--prop-lighting',default='derived',choices=['derived','unclamped','fullbright','match-baked-sun'])
    a=ap.parse_args(); rep={}; big,members=build(a.src_dir,a.src,a.stem,a.xsf_donor,rep,a.prop_lighting,a.material_flags_fix,a.light_params_fix,a.light_slots)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)),exist_ok=True); open(a.out,'wb').write(big)
    if a.members_dir:
        os.makedirs(a.members_dir,exist_ok=True)
        for nm,d in members.items(): open(os.path.join(a.members_dir,nm.split('/')[-1]),'wb').write(d)
    if a.report: json.dump(rep,open(a.report,'w'),indent=1,default=str)
    print(a.out,len(big),'bytes,',rep['seconds'],'s')
