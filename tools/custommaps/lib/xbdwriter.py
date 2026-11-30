"""PS2 course geometry (.pbd) -> Xbox course geometry (.xbd).  Main course file and sky file.

Every offset is computed from the output being written; nothing is carried over from the PS2 file.
Each section is built into its own buffer, laid out by Layout (which asserts order, alignment and no overlap),
and the finished file is re-parsed by check_xbd() which asserts every pointer and index is in range.
A successful build is NOT validation: compare against retail with validate_xbd.py.
"""
import struct, numpy as np, sys, os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from secA import section_a_bytes
from normals import coeffs
from grids import robust_full, patch_points, fd_derivs, tangent_from, unit
from ps2mesh import decode_mesh, chunk_tris
from anim import anim_extent
from palette import direction_palette
from lightslots import lights_of, choose, strongest

# PATCH_FLAGS | bit 31 when the PS2 patch word at 430 has 0x8000 (exact on 11 courses)
XBD_MAGIC=bytes.fromhex('00181e02'); PBD_MAGIC=bytes.fromhex('00151b01')
PATCH_FLAGS=337; PATCH_TAIL=(156,0); SEG_WORD31=0x00418799; PART_U1=0x12D754
SMOOTH_COS=np.cos(np.radians(30))
UNBAKED_EXTRA=0xFF808080   # extra colour 0x80 = ambient 1.0 (game: byte x 2/255): the texture as drawn on PS2
SKY_MAT_WORDS=(0x4C83A0,0x12D974,0x419B2F)   # sky materials words 5-7 on Xbox: same on all 275 retail sky materials

class BuildError(Exception): pass
def need(cond,msg):
    if not cond: raise BuildError(msg)

# ---------------------------------------------------------------- PS2 input
class PBD:
    def __init__(s,d):
        need(d[:4]==PBD_MAGIC,'not a PS2 .pbd (magic %s)'%d[:4].hex()); s.d=d
        H=struct.unpack_from('<34I',d,0); s.H=H
        (s.n_start,s.n_patch,s.n_inst,s.n_pinst,s.n_mat,s.n_mblk,s.n_light,s.n_spl,s.n_seg,s.n_flip,s.n_model,
         s.n_pmodel,s.n_tex,s.c14,s.c15)=H[1:16]
        s.off=dict(zip(['start','patch','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr',
                        'pmodel','o30','o31','hash','mesh'],H[16:34]))
        need(s.off['o30']==0 and s.off['o31']==0,'unknown PS2 sections 30/31 are not empty')
        need(s.n_start==0 and s.off['start']==0,'PS2 player-start section not empty (not seen in retail)')
    def span(s,name,count,size=None):
        """bytes of a section; fixed-size records are taken exactly, others up to the next section."""
        o=s.off[name]
        if not count: return b''
        need(o,f'{name}: count {count} but offset 0')
        if size: return s.d[o:o+count*size]
        nxt=sorted(v for v in s.H[16:34] if v>o)
        return s.d[o:nxt[0] if nxt else len(s.d)]

# ---------------------------------------------------------------- layout with assertions
class Layout:
    def __init__(s,header_size): s.pos=header_size; s.parts=[]; s.where={}
    def put(s,name,data,align=1,present=True):
        if not present or not data: s.where[name]=0; return 0
        s.pos=-(-s.pos//align)*align; s.where[name]=s.pos; s.parts.append((s.pos,name,bytes(data))); s.pos+=len(data); return s.where[name]
    def assemble(s,header):
        out=bytearray(s.pos); out[:len(header)]=header; end=len(header)
        for pos,name,data in s.parts:
            need(pos>=end,f'section {name} at {pos} overlaps previous data ending at {end}')
            out[pos:pos+len(data)]=data; end=pos+len(data)
        return bytes(out)

# ---------------------------------------------------------------- terrain patches
def ltg_cell(ltg,lo,hi):
    ox,oy,_=struct.unpack_from('<3f',ltg,4); size=struct.unpack_from('<f',ltg,40)[0]; width=struct.unpack_from('<I',ltg,44)[0]
    cx=((lo[0]+hi[0])/2-ox)/size; cy=((lo[1]+hi[1])/2-oy)/size
    return max(int(np.ceil(cx))-1,0)+width*max(int(np.ceil(cy))-1,0)

def patch_grids(raws,pal):
    """normal + tangent palette indices (64 each) per patch; see docs/xbox-format-notes.md 'Patch grids'."""
    r=np.repeat(np.arange(8),8); c=np.tile(np.arange(8),8); border=(r==0)|(r==7)|(c==0)|(c==7)
    own=[]; seam={}
    for raw in raws:
        a=coeffs(raw); pts=patch_points(a); N,_,_=robust_full(a,raw); Nu,ok=unit(N)
        own.append((a,pts,Nu,ok))
        for k in np.where(border&ok)[0]: seam.setdefault(tuple(np.round(pts[k]).astype(int)),[]).append(Nu[k])
    out=[]; stats=dict(undefined_normals=0,undefined_tangents=0)
    for raw,(a,pts,Nu,ok) in zip(raws,own):
        S=Nu.copy()
        for k in np.where(border&ok)[0]:
            L=seam[tuple(np.round(pts[k]).astype(int))]; v=sum((n for n in L if n@Nu[k]>=SMOOTH_COS),np.zeros(3)); S[k]=v/np.linalg.norm(v)
        if not ok.all():                      # still undefined after the inset: mean of the patch's defined normals
            stats['undefined_normals']+=int((~ok).sum()); m=S[ok].sum(0) if ok.any() else np.array([0,0,1.0])
            S[~ok]=m/(np.linalg.norm(m) or 1)
        du,dv=fd_derivs(pts,'central'); T=tangent_from(du,dv,raw); T=T-S*(T*S).sum(1,keepdims=True); Tu,okT=unit(T)
        if not okT.all():                     # collapsed edge: take the nearest defined grid vertex's tangent
            stats['undefined_tangents']+=int((~okT).sum()); good=np.where(okT)[0]
            for k in np.where(~okT)[0]:
                h=Tu[good[np.argmin((r[good]-r[k])**2+(c[good]-c[k])**2)]] if len(good) else (np.array([1.0,0,0]) if abs(S[k][0])<0.9 else np.array([0,1.0,0]))
                t=h-S[k]*(h@S[k]); l=np.linalg.norm(t)
                if l<1e-9: h=np.array([1.0,0,0]) if abs(S[k][0])<0.9 else np.array([0,1.0,0]); t=h-S[k]*(h@S[k]); l=np.linalg.norm(t)
                Tu[k]=t/l
        gN=(S@pal.T).argmax(1); gT=(Tu@pal.T).argmax(1)
        out.append((gN.astype('<u2'),gT.astype('<u2')))
    return out,stats

def build_patches(pbd,ltg,pal,bump_rank,n_tex,n_lightmaps):
    d=pbd.d; o=pbd.off['patch']; recs=[]; secA=[]; raws=[d[o+448*i:o+448*i+448] for i in range(pbd.n_patch)]
    grids,stats=patch_grids(raws,pal) if raws else ([],{})
    for raw,(gN,gT) in zip(raws,grids):
        surface,kind,vis,tex,lmid=struct.unpack_from('<I4h',raw,424)
        lo=struct.unpack_from('<3f',raw,336); hi=struct.unpack_from('<3f',raw,348)
        need(0<=tex<n_tex,f'patch texture {tex} out of range ({n_tex})')
        need(n_lightmaps is None or 0<=lmid<n_lightmaps,f'patch lightmap {lmid} out of range ({n_lightmaps})')
        rec=bytearray(720); rec[0:360]=raw[0:360]
        struct.pack_into('<6I',rec,360,surface,4,4,4,4,ltg_cell(ltg,lo,hi))
        rec[384:448]=raw[360:424]
        struct.pack_into('<4H',rec,448,tex,bump_rank[tex],lmid,0xFFFF)
        rec[456:584]=gN.tobytes(); rec[584:712]=gT.tobytes()
        need(vis&0xFFFF in (0,0x8000),f'patch flag word {vis&0xFFFF:#x} not seen in retail')
        struct.pack_into('<I2H',rec,712,PATCH_FLAGS|(0x80000000 if vis&0x8000 else 0),*PATCH_TAIL)
        recs.append(bytes(rec)); secA.append(section_a_bytes(raw))
    return b''.join(recs),b''.join(secA),stats

# ---------------------------------------------------------------- instances / lights / segments (Option A)
def baked_sun_factor(pbd):
    """How much brighter the sun baked into the props' PS2 colours is than the map's own sun light (1.0 on every
    retail course). A tool that copied another course's prop colours (Snowknife, from Garibaldi) gives > 1."""
    d=pbd.d; sun=None
    for i in range(pbd.n_light):
        if struct.unpack_from('<I',d,pbd.off['light']+92*i)[0]==0: sun=np.array(struct.unpack_from('<3f',d,pbd.off['light']+92*i+16)); break
    if sun is None or not (sun>0).all(): return 1.0
    r=[]
    for i in range(pbd.n_inst):
        c1=np.array(struct.unpack_from('<3f',d,pbd.off['inst']+256*i+128))
        if (c1>0).all(): r.append(float(np.mean(c1/(sun*128))))
    return float(np.percentile(r,90)) if r else 1.0   # fully lit props; ~1.0 on retail courses

# Light words 80/84 on every retail light (4,070 lights, 12 courses): sun (0, 2.0), ambient (1, 2.0), point (1|2, 2.0),
# spot (1|2, 4..55; most common 2, 10.0). Slopesmith writes (0, 0.0) on all of its lights.
RETAIL_LIGHT_TAIL={0:(0,2.0),3:(1,2.0),2:(2,2.0),1:(2,10.0)}
def light_order(pbd):
    """The game uses light 0 as the ambient light and light 1 as the sun (game code 0xFCC00: each instance lights
    with [extra colour or light 0, light (word 120 = 1), slot 124, slot 128]). Every retail course stores
    [ambient, sun, ...]; Slopesmith writes [sun, ambient, ...]. Returns the new order (list of old indices)."""
    d=pbd.d; t=[struct.unpack_from('<I',d,pbd.off['light']+92*i)[0] for i in range(pbd.n_light)]
    amb=[i for i,v in enumerate(t) if v==3]; sun=[i for i,v in enumerate(t) if v==0]
    if not amb or not sun: return list(range(pbd.n_light))
    first=[amb[0],sun[0]]; return first+[i for i in range(pbd.n_light) if i not in first]

def convert_lights(pbd,scale_sun_ambient=1.0,fix_params=False,order=None):
    src=pbd.span('light',pbd.n_light,92); order=order or list(range(pbd.n_light))
    b=bytearray(b''.join(src[92*i:92*i+92] for i in order)); fixed=0
    for i in range(pbd.n_light):
        t=struct.unpack_from('<I',b,92*i)[0]; k=0.5*(scale_sun_ambient if t in (0,3) else 1.0)
        c=struct.unpack_from('<3f',b,92*i+16); struct.pack_into('<3f',b,92*i+16,*[v*k for v in c])
        i2,f3=struct.unpack_from('<If',b,92*i+80)
        if fix_params and f3==0.0 and t in RETAIL_LIGHT_TAIL:
            struct.pack_into('<If',b,92*i+80,*RETAIL_LIGHT_TAIL[t]); fixed+=1
    return bytes(b)

def instance_lighting(pbd,lights,mode='derived',sun_scale=1.0,base_ambient=None):
    """Xbox instance bytes 116 (extra colour) and 132 (brightness), from the PS2 baked colours (rule found 2026-11-29).
    EA's PS2 tool baked: colour1 = sun*128 * (1-e) * b, ambient = 256*e + (1-e)*k*B (B = the course's base ambient,
    k a per-instance scale); the Xbox stores e as a grey 0xFFggg (g = floor(e*255)) and b as a float.
    Extra colour: exact on 9 of 11 retail courses. Brightness: exact on 7; on Snowdream, Pipedream and Aloha the
    Xbox values were re-lit by EA (mostly 1.0) and are not derivable from the PS2 data."""
    d=pbd.d; base=pbd.off['inst']; n=pbd.n_inst
    sun=next((np.array(L['col'])*sun_scale for L in lights if L['type']==0),None)
    amb=[struct.unpack_from('<3f',d,base+256*i+176) for i in range(n)]
    cand=[a for a in amb if a!=(256.0,256.0,256.0) and any(a)]
    B=np.array(max(set(cand),key=cand.count)) if cand else None
    if base_ambient is not None: B=np.array(base_ambient)   # the course's base ambient, when its instances are not all here
    out=[]
    for i in range(n):
        c=np.array(struct.unpack_from('<12f',d,base+256*i+128)); a=np.array(amb[i]); c1=c[0:3]
        if not c.any() and not a.any(): out.append((UNBAKED_EXTRA,1.0)); continue   # not baked (a newly placed prop)
        if B is None: e=0.0
        else:
            (u,v),*_=np.linalg.lstsq(np.c_[np.full(3,256.0),B],a,rcond=None); e=min(max(float(u),0.0),1.0)
        g=int(e*255+1e-3); extra=0 if g==0 else 0xFF000000|g*0x010101
        if sun is None or e>=1-1e-6: b=1.0
        else:
            den=sun*128*(1-e); m=np.abs(den)>1e-6
            b=float(np.mean(c1[m]/den[m])) if m.any() else 1.0
            b=max(b,0.0) if mode=='unclamped' else min(max(b,0.0),1.0)
        out.append((extra,b) if mode!='fullbright' else (0xFFFFFFFF,1.0))
    return out

def convert_instances(pbd,mode='derived',sun_scale=1.0,order=None,slots='none',base_ambient=None):
    d=pbd.d; lights=[]
    for i in range(pbd.n_light):
        b=pbd.off['light']+92*i
        lights.append(dict(type=struct.unpack_from('<I',d,b)[0],col=struct.unpack_from('<3f',d,b+16)))
    lit=instance_lighting(pbd,lights,mode,sun_scale,base_ambient); out=[]
    LS=lights_of(pbd.d,pbd.H) if slots!='none' else None
    for i in range(pbd.n_inst):
        r=d[pbd.off['inst']+256*i:pbd.off['inst']+256*i+256]; x=bytearray(144)
        x[0:64]=r[0:64]; x[64:76]=r[192:204]; x[76:100]=r[204:228]; x[100:112]=r[228:240]; x[112:116]=r[240:244]
        extra,bright=lit[i]
        s=[-1,-1]
        if slots!='none':
            lo=np.array(struct.unpack_from('<3f',r,204)); hi=np.array(struct.unpack_from('<3f',r,216))
            c2=np.array(struct.unpack_from('<3f',r,144)); c3=np.array(struct.unpack_from('<3f',r,160))
            # 'ps2': the lights EA's PS2 bake used for this prop (colours 2/3); 'ps2+strongest': props with no baked
            # local light get the two strongest local lights instead (Xbox-only: the PS2 draws those props without them)
            pick=choose(LS,lo,hi,c2,c3) if (c2.any() or c3.any()) else (strongest(LS,lo,hi) if slots=='ps2+strongest' else [])
            new_of={o:n for n,o in enumerate(order)} if order else None
            s=[(new_of[k] if new_of else k) for k in pick][:2]; s+= [-1]*(2-len(s))
        struct.pack_into('<IIiif2I',x,116,extra,1,s[0],s[1],bright,0,0)
        out.append(bytes(x))
    return b''.join(out)

def convert_materials(pbd,sky,fix_flags=False):
    b=bytearray(pbd.span('mat',pbd.n_mat,72))
    if sky:
        for i in range(pbd.n_mat): struct.pack_into('<3I',b,72*i+20,*SKY_MAT_WORDS)
    for i in range(pbd.n_mat):                     # retail flags always include 0x15008 (1,485/1,485 PS2 materials);
        f=struct.unpack_from('<I',b,72*i+64)[0]     # Slopesmith/Snowknife writes 0 / 0x40000 for some new materials
        if fix_flags and (f & 0x15008)==0: struct.pack_into('<I',b,72*i+64,f|0x15008)
    return bytes(b)   # main files: words 5-7 copied from PS2 (APPROXIMATE on Megaplex/Pipedream/Snowdream/Trick, retuned there)

def convert_segments(pbd):
    b=bytearray(pbd.span('seg',pbd.n_seg,128))
    for i in range(pbd.n_seg): struct.pack_into('<I',b,128*i+124,SEG_WORD31)
    return bytes(b)

# ---------------------------------------------------------------- prop models + section B
def _join(strips):
    out=[]
    for s in strips:
        if len(s)<3: continue
        if out: out+=[out[-1],s[0]] if len(out)%2==0 else [out[-1],out[-1],s[0]]
        out+=list(s)
    return out

def build_models(pbd,vbase_list):
    """returns (model pointer table, models blob, section-B vertex list).  vbase_list collects vertices (global)."""
    d=pbd.d; H=pbd.H; n=pbd.n_model
    if not n: return b'',b''
    ptrs=struct.unpack_from(f'<{n}I',d,pbd.off['mptr']); blobs=[]
    for mi,pt in enumerate(ptrs):
        m=pbd.off['model']+pt; ph=struct.unpack_from('<14I',d,m); scale=[s if s else 1.0 for s in struct.unpack_from('<3f',d,m+24)]
        nobj=ph[1]; objs=[struct.unpack_from('<6i',d,m+ph[2]+24*j) for j in range(nobj)]
        vmap={}; mesh_blocks={}; total_idx=0; entries=0
        def vid(p,nr,uv):
            nl=np.linalg.norm(nr); nr=nr/nl if nl>0 else nr
            k=struct.pack('<8f',*p,*nr,*uv)
            if k not in vmap: vmap[k]=len(vbase_list); vbase_list.append(k)
            return vmap[k]
        for j,oh in enumerate(objs):
            if oh[1]<=0: continue
            need(oh[2]==oh[1] and oh[3]==oh[1],f'model {mi} obj {j}: PS2 LODs differ (not supported)')
            blk=m+ph[2]+24*j+oh[1]; mc=struct.unpack_from('<I',d,blk+32)[0]; e=blk+44+4*mc; ents=[]
            for k in range(mc):
                elen,mat,dlen,start=struct.unpack_from('<4I',d,e)
                strips=[]
                for ch in decode_mesh(d,pbd.off['mesh']+start,dlen,scale):
                    ids=[vid(ch['pos'][q],ch['nrm'][q],ch['uv'][q]) for q in range(len(ch['pos']))]; b0=0
                    for L in ch['strips']: strips.append(ids[b0:b0+L]); b0+=L
                idx=_join(strips); need(len(idx)<65536,'strip too long')
                ents.append(struct.pack('<3IHH',16+2*len(idx),mat,12,1,len(idx))+struct.pack(f'<{len(idx)}H',*idx) if idx else
                            struct.pack('<3IHH',16,mat,12,1,0))
                total_idx+=len(idx); entries+=1; e+=elen
            tbl=b''; pos=44+4*mc
            for k,en in enumerate(ents): tbl+=struct.pack('<I',pos-(44+4*k)); pos+=len(en)
            body=d[blk+4:blk+44]+tbl+b''.join(ents)
            mesh_blocks[j]=struct.pack('<I',4+len(body))+body
        # layout: header, object headers, matrices (16-aligned), mesh blocks, animation; length padded to 16
        pos=60+24*nobj; mats=[j for j,oh in enumerate(objs) if oh[5]!=-1]; mpos={}
        if mats:
            pos=-(-pos//16)*16
            for j in mats: mpos[j]=pos; pos+=64
        bpos={}
        for j in sorted(mesh_blocks): bpos[j]=pos; pos+=len(mesh_blocks[j])
        apos={}; adata={}
        for j,oh in enumerate(objs):
            if oh[4]:
                a=m+ph[2]+24*j+oh[4]; ext=anim_extent(d,a); adata[j]=d[a:a+ext]; apos[j]=pos; pos+=ext
        L=-(-pos//16)*16; out=bytearray(L)
        struct.pack_into('<15I',out,0,L,nobj,60,ph[3],0,ph[4],ph[5],ph[6],ph[7],ph[8],ph[9],ph[10],entries,total_idx,max(2*(entries-1),0))
        for j,oh in enumerate(objs):
            at=60+24*j
            mesh=bpos[j]-at if j in bpos else 0
            struct.pack_into('<6i',out,at,oh[0],mesh,mesh,mesh,apos[j]-at if j in apos else 0,mpos[j]-at if j in mpos else -1)
            if j in mpos: src=m+ph[2]+24*j+oh[5]; out[mpos[j]:mpos[j]+64]=d[src:src+64]
            if j in bpos: out[bpos[j]:bpos[j]+len(mesh_blocks[j])]=mesh_blocks[j]
            if j in apos: out[apos[j]:apos[j]+len(adata[j])]=adata[j]
        blobs.append(bytes(out))
    table=[]; pos=0
    for b in blobs: table.append(pos); pos+=len(b)
    return struct.pack(f'<{n}I',*table),b''.join(blobs)

def build_particle_models(pbd):
    d=pbd.d; n=pbd.n_pmodel
    if not n: return b'',b''
    ptrs=struct.unpack_from(f'<{n}I',d,pbd.off['pmptr']); blobs=[]
    for pt in ptrs:
        m=pbd.off['pmodel']+pt; h=struct.unpack_from('<8I',d,m); need(h[2]==32 and not any(h[6:8]),'unexpected PS2 particle-model header')
        cnt=h[1]; ents=[list(struct.unpack_from('<4i',d,m+32+16*i)) for i in range(cnt)]; objs=b''; pos=16*cnt
        for e in ents:
            o=m+32+e[1]; size=struct.unpack_from('<I',d,o)[0]; ob=bytearray(d[o:o+size]); struct.pack_into('<I',ob,28,PART_U1)
            e[1]=pos; objs+=bytes(ob); pos+=size
        body=struct.pack('<6I',0,cnt,24,*h[3:6])+b''.join(struct.pack('<4i',*e) for e in ents)+objs
        L=-(-len(body)//16)*16; body=struct.pack('<I',L)+body[4:]+b'\0'*(L-len(body)); blobs.append(body)
    table=[]; pos=0
    for b in blobs: table.append(pos); pos+=len(b)
    return struct.pack(f'<{n}I',*table),b''.join(blobs)

# ---------------------------------------------------------------- whole file
def write_xbd(pbd_bytes,ltg_bytes=None,sky=False,n_tex=None,n_lightmaps=None,palette=None,report=None,prop_lighting='derived',material_flags_fix=False,light_params_fix=False,light_slots='auto'):
    """prop_lighting: 'derived' (retail rule, brightness clamped to [0,1]), 'unclamped' (brightness may exceed 1,
    for maps whose baked prop colours are brighter than their sun), 'fullbright' (diagnostic: every prop unlit/full)."""
    """pbd_bytes: PS2 .pbd (main or sky). ltg_bytes: the course's .ltg (main file only).
    n_tex: texture count declared in the header (main: PS2 value; sky: entries in the sky texture bank)."""
    p=PBD(pbd_bytes); rep=report if report is not None else {}
    n_tex=p.n_tex if n_tex is None else n_tex
    pal=palette if palette is not None else (direction_palette() if not sky else None)
    if p.n_patch: need(ltg_bytes is not None and pal is not None,'terrain patches need the .ltg and the palette')
    tex_ids=sorted({struct.unpack_from('<h',p.d,p.off['patch']+448*i+432)[0] for i in range(p.n_patch)})
    bump_rank={t:k for k,t in enumerate(tex_ids)}; rep['terrain_textures']=tex_ids
    f=baked_sun_factor(p) if not sky else 1.0; rep['baked_sun_factor']=round(f,4)
    sun_scale=f if (prop_lighting=='match-baked-sun' and f>1.05) else 1.0; rep['sun_ambient_scale']=round(sun_scale,4)
    patches,secA,gstats=build_patches(p,ltg_bytes,pal,bump_rank,n_tex,n_lightmaps) if p.n_patch else (b'',b'',{})
    rep['grid_stats']=gstats
    verts=[]; mptr,models=build_models(p,verts); pmptr,pmodels=build_particle_models(p)
    need(len(verts)<65536,f'{len(verts)} prop vertices: Xbox indices are 16-bit')
    secB=struct.pack('<3I',len(verts),0,0)+b''.join(verts) if verts else b''
    hashb=p.span('hash',1 if p.off['hash'] else 0)
    if hashb: hashb=hashb[:struct.unpack_from('<I',hashb,0)[0]]
    Lo=Layout(156)
    Lo.put('patch',patches,16); Lo.put('secA',secA); Lo.put('secB',secB)
    order=light_order(p) if not sky else None
    if light_slots=='auto':
        # EA's lights always carry a non-zero word 84 (2.0 .. 55); Slopesmith writes 0 on every light. Slopesmith maps:
        # props without baked local light get the strongest local lights; EA courses: only the PS2 bake's lights.
        slope=any(struct.unpack_from('<f',p.d,p.off['light']+92*i+84)[0]==0.0 for i in range(p.n_light))
        light_slots='ps2+strongest' if slope else 'ps2'
    rep['light_slots']=light_slots
    Lo.put('inst',convert_instances(p,'derived' if prop_lighting=='match-baked-sun' else prop_lighting,sun_scale,order,light_slots),16)
    Lo.put('pinst',p.span('pinst',p.n_pinst,112)); Lo.put('mat',convert_materials(p,sky,material_flags_fix)); Lo.put('mblk',p.span('mblk',p.n_mblk))
    rep['light_order_changed']=bool(order and order[:2]!=[0,1])
    rep['light_order']=order
    Lo.put('light',convert_lights(p,sun_scale,light_params_fix,order)); Lo.put('spl',p.span('spl',p.n_spl)); Lo.put('seg',convert_segments(p))
    Lo.put('flip',p.span('flip',p.n_flip)); Lo.put('mptr',mptr); Lo.put('model',models,16)
    Lo.put('pmptr',pmptr,16); Lo.put('pmodel',pmodels,16); Lo.put('hash',hashb)
    Lo.put('pal',pal.tobytes() if pal is not None else b'')
    W=Lo.where
    counts=[p.n_start,p.n_patch,0 if sky else 1,1,p.n_inst,p.n_pinst,p.n_mat,p.n_mblk,p.n_light,p.n_spl,p.n_seg,p.n_flip,
            p.n_model,p.n_pmodel,n_tex,p.c14,p.c15,0 if pal is None else len(pal),0]
    offs=[W[k] for k in ['patch','secA','secB','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr','pmodel']]+[0,0,W['hash'],W['pal']]
    header=XBD_MAGIC+struct.pack('<19I19I',*counts,*offs)
    out=Lo.assemble(header); check_xbd(out,sky); rep['sections']=dict(W); rep['size']=len(out); rep['vertices']=len(verts)
    return out

# ---------------------------------------------------------------- re-parse and assert
def check_xbd(x,sky=False):
    need(x[:4]==XBD_MAGIC,'magic'); C=struct.unpack_from('<19I',x,4); O=struct.unpack_from('<19I',x,80)
    names=['patch','secA','secB','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr','pmodel','o35','o36','hash','pal']
    present=[(o,n) for o,n in zip(O,names) if o]
    need([o for o,_ in present]==sorted(o for o,_ in present),'sections out of order')
    for o,n in present: need(156<=o<len(x),f'{n} offset {o} out of file')
    need(not O[15] and not O[16],'unknown sections 35/36 set')
    sizes={'patch':720*C[1],'secA':320*C[1],'inst':144*C[4],'pinst':112*C[5],'mat':72*C[6],'light':92*C[8],'seg':128*C[10],'pal':12*C[17]}
    ends=[o for o,_ in present][1:]+[len(x)]
    for (o,n),e in zip(present,ends):
        if n in sizes: need(o+sizes[n]<=e,f'{n}: {sizes[n]} bytes do not fit before next section')
    nv=0
    if O[2]: nv=struct.unpack_from('<I',x,O[2])[0]; need(O[2]+12+32*nv<=ends[[n for _,n in present].index('secB')],'section B overflows')
    for i in range(C[1]):
        b=O[0]+720*i; t=struct.unpack_from('<4H',x,b+448); g=struct.unpack_from('<128H',x,b+456)
        need(t[0]<C[14] and t[3]==0xFFFF,f'patch {i} texture slot'); need(max(g)<C[17],f'patch {i} grid index out of palette')
    blocks=[]
    if C[7]:
        q=O[6]
        for b in range(C[7]):
            k=struct.unpack_from('<I',x,q)[0]; ids=struct.unpack_from(f'<{k}I',x,q+4); need(all(i<C[6] for i in ids),f'material block {b} refers past the materials')
            blocks.append(k); q+=4+4*k
        need(q<=ends[[n for _,n in present].index('mblk')],'material blocks overflow their section')
    if C[12]:
        ptrs=struct.unpack_from(f'<{C[12]}I',x,O[11]); mend=ends[[n for _,n in present].index('model')]-O[12]
        for mi,pt in enumerate(ptrs):
            m=O[12]+pt; h=struct.unpack_from('<15I',x,m); need(pt%16==0 and pt+h[0]<=mend,f'model {mi} out of section')
            for j in range(h[1]):
                at=m+60+24*j; oh=struct.unpack_from('<6i',x,at)
                for v in (oh[1],oh[4]): need(v==0 or 0<at-m+v<h[0],f'model {mi} obj {j} offset out of model')
                need(oh[5]==-1 or (0<at-m+oh[5]<=h[0]-64 and (at+oh[5])%16==0),f'model {mi} obj {j} matrix')
                if oh[1]>0:
                    blk=at+oh[1]; bl,=struct.unpack_from('<I',x,blk); mc=struct.unpack_from('<I',x,blk+32)[0]; need(blk+bl<=m+h[0],'mesh block overflows model')
                    for k in range(mc):
                        e=blk+44+4*k+struct.unpack_from('<I',x,blk+44+4*k)[0]; need(e<blk+bl,'mesh entry outside block')
                        elen,mat,hs,ns,cnt=struct.unpack_from('<3IHH',x,e); need(e+elen<=blk+bl and elen==16+2*cnt,'mesh entry length')
                        if cnt: need(max(struct.unpack_from(f'<{cnt}H',x,e+16))<nv,f'model {mi}: vertex index out of section B')
                        need(h[3]<len(blocks) and mat<blocks[h[3]],f'model {mi}: material {mat} not in its material block {h[3]}')
    return True
