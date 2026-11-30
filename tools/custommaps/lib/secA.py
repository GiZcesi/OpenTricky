import struct
M=[[1,0,0,0],[1,1/3,0,0],[1,2/3,1/3,0],[1,1,1,1]]
def section_a(raw):
    C=[struct.unpack_from('<4f',raw,80+16*k)[:3] for k in range(16)]
    a=[[None]*4 for _ in range(4)]
    for k,c in enumerate(C):
        r,cc=divmod(k,4); a[3-r][3-cc]=c
    uv=[struct.unpack_from('<4f',raw,16+16*k)[:2] for k in range(4)]
    out=[]
    for p in range(4):
        for q in range(4):
            pos=[sum(M[p][i]*M[q][j]*a[i][j][t] for i in range(4) for j in range(4)) for t in range(3)]
            out.append((pos,p,q))
    return out,uv
def section_a_bytes(raw):
    pts,uv=section_a(raw); c=[uv[k] for k in (2,0,3,1)]; out=b''
    for pos,p,q in pts:
        s,t=p/3,q/3
        e=[(1-s)*(1-t)*c[0][a]+(1-s)*t*c[1][a]+s*(1-t)*c[2][a]+s*t*c[3][a] for a in range(2)]
        out+=struct.pack('<5f',*pos,*e)
    return out
