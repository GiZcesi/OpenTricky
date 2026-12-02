"""PS2 SHPS texture banks -> Xbox SHPX banks."""
import numpy as np, struct
from texdec import records, ps2_decode
from dxtenc import encode_dxt, box_mips
from shpx import write_bank
from bumpgen import lum_raw, bump_normals
from shape import bank
REC69=bytes.fromhex('69000000000001000000000000000000')
def _ps2_rgba(raw):
    a=ps2_decode(raw,pal_swizzle=False).astype(int); a[...,:3]=np.minimum(a[...,:3]*2,255); return a.astype(np.uint8)
def color_entry(raw,levels=4):
    img=_ps2_rgba(raw); opaque=img[...,3].min()==255
    kind=1 if opaque else 3; data=b''.join(encode_dxt(m,kind) for m in box_mips(img,levels))
    data+=b'\0'*(-len(data)%16)            # pixel data padded to 16 bytes (retail)
    if levels==1: data+=b'\0'*16            # sky entries carry 16 extra zero bytes (retail)
    return dict(type=0x60 if opaque else 0x61,w=img.shape[1],h=img.shape[0],mips=levels-1,data=data)
def convert_color_bank(ps2_bytes,base,group,levels=4):
    """main bank: levels=4, group G295; sky bank: levels=1 (no mips), group G278"""
    _,_,E=bank(ps2_bytes); return write_bank(base,group,[color_entry(e['raw'],levels) for e in E])
def lightmap_entry(raw,used=None):
    """used: optional (h,w) bool mask of texels referenced by terrain patches; unused texels are black in retail"""
    r=records(raw)[0]; p=np.frombuffer(r['data'][:r['w']*r['h']*4],np.uint8).reshape(-1,4).astype(float)
    L=np.clip(np.rint((0.5-p[:,:3]/255)*(p[:,3:4]/128)*255),0,255).astype(np.uint8)
    if used is not None: L[~used.reshape(-1)]=0
    bgra=np.c_[L[:,2],L[:,1],L[:,0],np.full(len(L),255,np.uint8)].astype(np.uint8)
    return dict(type=0x7D,w=r['w'],h=r['h'],mips=0,data=bgra.tobytes())
def lightmap_usage(patches,pages,size=128):
    """patches: iterable of (lightmap rect (x,y,w,h) in 0..1, page index) -> list of bool masks"""
    used=[np.zeros((size,size),bool) for _ in range(pages)]
    for (x,y,w,h),page in patches:
        if 0<=page<pages:
            x0,y0,ww,hh=[int(round(v*size)) for v in (x,y,w,h)]; used[page][max(0,y0):y0+hh,max(0,x0):x0+ww]=True
    return used
def convert_lightmap_bank(ps2_bytes,base,usage=None):
    _,_,E=bank(ps2_bytes)
    return write_bank(base,b'G278',[lightmap_entry(e['raw'],usage[i] if usage else None) for i,e in enumerate(E)])
def _pack565(N):
    c=np.clip((N+1)/2,0,1); r=np.rint(c[...,0]*31).astype(int); g=np.rint(c[...,1]*63).astype(int); b=np.rint(c[...,2]*31).astype(int)
    return ((r<<11)|(g<<5)|b).astype('<u2').tobytes()
def bump_entry(raw,k=0.05):
    L=lum_raw(ps2_decode(raw,pal_swizzle=False,alpha_fix=False)); N=bump_normals(L,k); levels=[N]
    for _ in range(3):
        a=levels[-1]; h,w=a.shape[:2]; b=a.reshape(h//2,2,w//2,2,3).mean((1,3)); levels.append(b/np.linalg.norm(b,axis=-1,keepdims=True))
    return dict(type=0x78,w=N.shape[1],h=N.shape[0],mips=3,data=b''.join(_pack565(l) for l in levels),extra_records=[REC69])
def convert_bump_bank(ps2_main_bytes,terrain_tex_ids,base):
    _,_,E=bank(ps2_main_bytes); return write_bank(base,b'G295',[bump_entry(E[t]['raw']) for t in sorted(terrain_tex_ids)])
