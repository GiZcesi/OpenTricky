"""Vectorised DXT1 / DXT3 encoder (principal-axis endpoint fit + refinement) and mip chain builder."""
import numpy as np, struct
def _to565(c):
    c=np.clip(np.rint(c),0,255).astype(int); return ((c[...,0]*31+127)//255<<11)|((c[...,1]*63+127)//255<<5)|((c[...,2]*31+127)//255)
def _from565(v):
    return np.stack([((v>>11)&31)*255//31,((v>>5)&63)*255//63,(v&31)*255//31],-1).astype(float)
def _blocks(img):
    h,w=img.shape[:2]; H,W=max(4,h),max(4,w)
    if (h,w)!=(H,W): img=np.pad(img,((0,H-h),(0,W-w),(0,0)),mode='edge')
    return img.reshape(H//4,4,W//4,4,img.shape[2]).transpose(0,2,1,3,4).reshape(-1,16,img.shape[2]), H//4, W//4
def _color_block(px):
    # px: (n,16,3) float
    mean=px.mean(1,keepdims=True); c=px-mean
    cov=np.einsum('nki,nkj->nij',c,c); v=np.ones((len(px),3))
    for _ in range(8): v=np.einsum('nij,nj->ni',cov,v); v/=np.maximum(np.linalg.norm(v,axis=1,keepdims=True),1e-9)
    t=np.einsum('nki,ni->nk',c,v); lo=mean[:,0]+v*t.min(1)[:,None]; hi=mean[:,0]+v*t.max(1)[:,None]
    best=None
    for it in range(2):
        e0=_to565(hi); e1=_to565(lo)
        sw=e0<e1; e0,e1=np.where(sw,e1,e0),np.where(sw,e0,e1)          # 4-colour mode needs c0>c1
        same=e0==e1; e0=np.where(same&(e0<0xFFFF),e0+1,e0)
        p0=_from565(e0); p1=_from565(e1)
        pal=np.stack([p0,p1,(2*p0+p1)/3,(p0+2*p1)/3],1)                   # (n,4,3)
        d=((px[:,:,None,:]-pal[:,None,:,:])**2).sum(-1); idx=d.argmin(2)
        # least-squares refinement of endpoints given indices
        wts=np.array([1,0,2/3,1/3])[idx]; a=wts; b=1-wts
        A11=(a*a).sum(1); A22=(b*b).sum(1); A12=(a*b).sum(1); det=A11*A22-A12*A12
        ok=np.abs(det)>1e-6
        r0=np.einsum('nk,nki->ni',a,px); r1=np.einsum('nk,nki->ni',b,px)
        hi=np.where(ok[:,None],(A22[:,None]*r0-A12[:,None]*r1)/np.where(ok,det,1)[:,None],hi)
        lo=np.where(ok[:,None],(A11[:,None]*r1-A12[:,None]*r0)/np.where(ok,det,1)[:,None],lo)
    return e0,e1,idx
def encode_dxt(img,kind):
    """img (h,w,4) uint8 RGBA -> bytes. kind 1 = DXT1 (opaque), 3 = DXT3."""
    B,bh,bw=_blocks(img.astype(float)); e0,e1,idx=_color_block(B[:,:,:3])
    bits=(idx.astype(np.uint64)<<(2*np.arange(16,dtype=np.uint64))).sum(1)
    out=bytearray()
    if kind==3:
        a4=np.clip(np.rint(B[:,:,3]/17),0,15).astype(np.uint64); abits=(a4<<(4*np.arange(16,dtype=np.uint64))).sum(1)
        for i in range(len(B)): out+=struct.pack('<QHHI',int(abits[i]),int(e0[i]),int(e1[i]),int(bits[i]))
    else:
        for i in range(len(B)): out+=struct.pack('<HHI',int(e0[i]),int(e1[i]),int(bits[i]))
    return bytes(out)
def box_mips(img,levels=4):
    out=[img.astype(float)]
    for _ in range(levels-1):
        a=out[-1]; h,w=a.shape[:2]; out.append(a.reshape(h//2,2,w//2,2,-1).mean((1,3)))
    return [np.clip(np.rint(m),0,255).astype(np.uint8) for m in out]
