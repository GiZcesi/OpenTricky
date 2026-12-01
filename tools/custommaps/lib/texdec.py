import struct, numpy as np
def records(raw):
    o=0; out=[]
    while True:
        t=raw[o]; nxt=int.from_bytes(raw[o+1:o+4],'little'); w,h=struct.unpack_from('<HH',raw,o+4); flags=struct.unpack_from('<H',raw,o+12)[0]; mipf=struct.unpack_from('<H',raw,o+14)[0] if o+16<=len(raw) else 0
        end=o+nxt if nxt else len(raw); out.append(dict(type=t,w=w,h=h,flags=flags,mips=mipf>>12,data=raw[o+16:end])); 
        if not nxt or o+nxt>=len(raw): break
        o+=nxt
    return out
def pal_unswizzle(p):
    idx=np.arange(len(p)); pos=(idx&0xE7)|((idx&0x08)<<1)|((idx&0x10)>>1); return p[pos]
def ps2_decode(raw, pal_swizzle=True, alpha_fix=True):
    R=records(raw); img=R[0]; w,h=img['w'],img['h']
    if img['type']==2:
        pal=np.frombuffer(R[1]['data'][:1024],np.uint8).reshape(256,4).copy()
        if pal_swizzle: pal=pal_unswizzle(pal)
        if alpha_fix and pal[:,3].max()<=0x80: pal[:,3]=np.minimum(pal[:,3].astype(int)*2,255)
        ind=np.frombuffer(img['data'][:w*h],np.uint8).reshape(h,w); return pal[ind]
    if img['type']==5:
        a=np.frombuffer(img['data'][:w*h*4],np.uint8).reshape(h,w,4).copy()
        if alpha_fix and a[...,3].max()<=0x80: a[...,3]=np.minimum(a[...,3].astype(int)*2,255)
        return a
    raise ValueError(img['type'])
def _565(c):
    r=((c>>11)&31)*255//31; g=((c>>5)&63)*255//63; b=(c&31)*255//31; return np.stack([r,g,b],-1)
def dxt_decode(data,w,h,kind):
    bw,bh=max(1,w//4),max(1,h//4); out=np.zeros((h,w,4),np.uint8); bs=8 if kind==1 else 16
    for by in range(bh):
        for bx in range(bw):
            o=(by*bw+bx)*bs; ab=None
            if kind!=1: ab=data[o:o+8]; o+=8
            c0,c1,bits=struct.unpack_from('<HHI',data,o)
            p0=_565(np.array(c0)).astype(int); p1=_565(np.array(c1)).astype(int)
            if kind!=1 or c0>c1: cols=[p0,p1,(2*p0+p1)//3,(p0+2*p1)//3]; alpha3=255
            else: cols=[p0,p1,(p0+p1)//2,np.array([0,0,0])]; alpha3=0
            if kind==3: A=[((int.from_bytes(ab,'little')>>(4*i))&15)*17 for i in range(16)]
            elif kind==5:
                a0,a1=ab[0],ab[1]; av=[a0,a1]+([((6-i)*a0+(i+1)*a1)//7 for i in range(6)] if a0>a1 else [((4-i)*a0+(i+1)*a1)//5 for i in range(4)]+[0,255])
                ai=int.from_bytes(ab[2:8],'little'); A=[av[(ai>>(3*i))&7] for i in range(16)]
            for i in range(16):
                ci=(bits>>(2*i))&3; y,x=by*4+i//4,bx*4+i%4
                if y<h and x<w:
                    out[y,x,:3]=cols[ci]; out[y,x,3]= (A[i] if kind!=1 else (alpha3 if ci==3 and not c0>c1 else 255))
    return out
def morton_unswizzle(a,w,h,bpp):
    out=np.zeros((h,w)+a.shape[1:],a.dtype); 
    def mort(x,y):
        r=0;b=0;i=0
        while (1<<i)<max(w,h):
            if (1<<i)<w: r|=((x>>i)&1)<<b; b+=1
            if (1<<i)<h: r|=((y>>i)&1)<<b; b+=1
            i+=1
        return r
    for y in range(h):
        for x in range(w): out[y,x]=a[mort(x,y)]
    return out
def xbox_decode(raw, kind5=False, swz=True):
    R=records(raw); img=R[0]; w,h,t=img['w'],img['h'],img['type']
    if t==0x60: return dxt_decode(img['data'],w,h,1)
    if t==0x61: return dxt_decode(img['data'],w,h,5 if kind5 else 3)
    if t==0x7d:
        a=np.frombuffer(img['data'][:w*h*4],np.uint8).reshape(w*h,4)
        a=morton_unswizzle(a,w,h,4) if swz else a.reshape(h,w,4)
        return a[...,[2,1,0,3]]   # BGRA -> RGBA
    raise ValueError(hex(t))
def r565_normals(raw,w,h,swz):
    d=np.frombuffer(raw[:w*h*2],'<u2').astype(int)
    if swz: d=morton_unswizzle(d,w,h,2).reshape(-1)
    r=((d>>11)&31)/31; g=((d>>5)&63)/63; b=(d&31)/31
    return np.stack([r*2-1,g*2-1,b*2-1],-1).reshape(h,w,3)
def xbox_mips(raw):
    """decode all mip levels of an Xbox DXT/32-bit image record"""
    R=records(raw); img=R[0]; w,h,t=img['w'],img['h'],img['type']; d=img['data']; out=[]; o=0
    for _lv in range(img['mips']+1):
        if t==0x60: n=max(1,w//4)*max(1,h//4)*8; out.append(dxt_decode(d[o:o+n],w,h,1))
        elif t==0x61: n=max(1,w//4)*max(1,h//4)*16; out.append(dxt_decode(d[o:o+n],w,h,3))
        elif t==0x7d: n=w*h*4; out.append(np.frombuffer(d[o:o+n],np.uint8).reshape(h,w,4)[...,[2,1,0,3]])
        elif t==0x78: n=w*h*2; out.append(r565_normals(d[o:o+n],w,h,False))
        else: break
        o+=n; w//=2; h//=2
    return out
