"""Independent PS2 (.pbd) prop-mesh decoder: parses the VIF command stream of each mesh entry."""
import struct, numpy as np
from vif import vif_stream
def ps2_models(p):
    H=struct.unpack_from('<34I',p,0); n=H[11]; oPtr,oMod,oMesh=H[26],H[27],H[33]
    ptrs=struct.unpack_from(f'<{n}I',p,oPtr); out=[]
    for pt in ptrs:
        m=oMod+pt; hdr=struct.unpack_from('<14I',p,m)
        scale=struct.unpack_from('<3f',p,m+24)
        objs=[]
        for j in range(hdr[1]):
            o=m+hdr[2]+24*j; oh=struct.unpack_from('<6i',p,o)
            meshes=[]
            if oh[1]>0:
                blk=o+oh[1]; mc=struct.unpack_from('<I',p,blk+32)[0]; e=blk+44+4*mc
                for k in range(mc):
                    elen,mat,dlen,start=struct.unpack_from('<4I',p,e); meshes.append((mat,oMesh+start,dlen)); e+=elen
            objs.append((oh,meshes))
        out.append(dict(hdr=hdr,scale=[s if s else 1.0 for s in scale],objs=objs))
    return out
def decode_mesh(p,start,length,scale):
    """returns list of chunks: dict(strips=[len...], uv=(n,2), nrm=(n,3), pos=(n,3))"""
    chunks=[]; cur=None
    for pos0,c,n,imm,pl in vif_stream(p,start,start+length):
        if c<0x60: continue
        kind=c&0xF
        if kind==12 and n==2:          # V4-32 chunk header -> new chunk
            cur=dict(strips=None,uv=None,nrm=None,pos=None); chunks.append(cur); continue
        if cur is None: continue
        if kind==6:                     # V2-8: strip lengths (u16, x3)
            cur['strips']=[v//3 for v in struct.unpack_from(f'<{n}H',pl)]
        elif kind==5:                   # V2-16 UV
            cur['uv']=np.array(struct.unpack_from(f'<{2*n}h',pl),dtype=float).reshape(n,2)/4096.0
        elif kind==9:                   # V3-16: normals first, then positions
            a=np.array(struct.unpack_from(f'<{3*n}h',pl),dtype=float).reshape(n,3)/32768.0
            if cur['nrm'] is None: cur['nrm']=a
            else: cur['pos']=a*np.array(scale)
    return [c for c in chunks if c['pos'] is not None]
def chunk_tris(ch):
    tris=[]; base=0
    for L in ch['strips']:
        for i in range(L-2):
            a,b,c=base+i,base+i+1,base+i+2
            tris.append((a,b,c) if i%2==0 else (b,a,c))
        base+=L
    return tris
