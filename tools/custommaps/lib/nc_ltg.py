"""World grid (.ltg) for a custom course: port of SSX-Library LTGHandler.RegenerateCentreLTG + SaveLTGFile and
Snowknife's use of it (template states from the retail grid, original scenery delisted, WorldGridOrigin.Align).
Single-precision arithmetic as in C# (System.Numerics.Vector3). Produces the PS2-layout file; the Xbox file is
build_course.convert_ltg of it (version byte, light order)."""
import struct, math, numpy as np
f32=np.float32
V=lambda *a: np.array(a,f32)

def read_states(ltg):
    """Instance index -> 0 (instance list), 1 (race list), 2 (gem list), as FindIfInstaneState on the template.
    A node's instance block is [InstanceIndex..., GemIndex..., RaceInstanceIndex...]."""
    d=ltg; H=struct.unpack_from('<9ff5if2i2i',d,4)
    pc,plc=H[10],H[11]; nw=H[16]; plo=H[18]
    offs=struct.unpack_from(f'<{pc*plc}i',d,plo); st={}
    for y in range(plc):
        for x in range(pc):
            o=offs[y*pc+x]
            if not o: continue
            for k in range(nw*nw):
                n=o+84+76*k
                pcnt,icnt,igc=struct.unpack_from('<3h',d,n+36); io=struct.unpack_from('<i',d,n+56)[0]
                if igc>=icnt: inst=struct.unpack_from(f'<{icnt}i',d,o+io); gem=struct.unpack_from(f'<{igc-icnt}i',d,o+io+4*icnt); race=()
                else: inst=struct.unpack_from(f'<{igc}i',d,o+io); race=struct.unpack_from(f'<{icnt-igc}i',d,o+io+4*igc); gem=()
                # FindIfInstaneState scans cells in order and returns the first list that holds the index
                for i in inst: st.setdefault(i,0)
                for i in gem: st.setdefault(i,2)
                for i in race: st.setdefault(i,1)
    return st

def _lerp(a,b): return (a*f32(0.5))+(b*f32(0.5))

def _pt_in(p,lo,hi): return p[0]>=lo[0] and p[0]<=hi[0] and p[1]>=lo[1] and p[1]<=hi[1]
def _squares(alo,ahi,blo,bhi):
    a=[alo,V(ahi[0],alo[1],0),ahi,V(alo[0],ahi[1],0)]; b=[blo,V(bhi[0],blo[1],0),bhi,V(blo[0],bhi[1],0)]
    return any(_pt_in(p,blo,bhi) for p in (a[0],a[2],a[1],a[3])) or any(_pt_in(p,alo,ahi) for p in b)

def _cell_index(v,size,lower):
    t=float(f32(int(f32(v/size))))
    if math.fmod(float(v),float(size))!=0: t+= -1 if lower else 1
    return t

def regenerate(template,patches,instances,segments,lights,particles,cell=10000.0,width=4):
    """patches/segments/particles: lists of (lo,hi); instances: (lo,hi,state); lights: (type,lo,hi,pos).
    Returns the PS2-layout .ltg bytes."""
    size=f32(cell); node=f32(size/f32(width))
    W1=V(0,0,0); W2=V(0,0,0)
    for lst in (patches,[(a,b) for a,b,_ in instances],segments,[(a,b) for _,a,b,_ in lights],particles):
        for lo,hi in lst: W1=np.minimum(W1,lo); W2=np.maximum(W2,hi)
    sx=_cell_index(W1[0],size,True); sy=_cell_index(W1[1],size,True)
    ex=_cell_index(W2[0],size,False); ey=_cell_index(W2[1],size,False)
    PX=int(ex-sx); PY=int(ey-sy)
    pdone=[False]*len(patches); idone=[False]*len(instances); sdone=[False]*len(segments); qdone=[False]*len(particles)
    cells={}; used=0
    pcen=[(f32((lo[0]+hi[0])*f32(0.5)),f32((lo[1]+hi[1])*f32(0.5))) for lo,hi in patches]
    imid=[_lerp(lo,hi) for lo,hi,_ in instances]; smid=[_lerp(lo,hi) for lo,hi in segments]; qmid=[_lerp(lo,hi) for lo,hi in particles]
    for y in range(PY):
        for x in range(PX):
            B1=V(f32(sx+x)*size,f32(sy+y)*size,0); B2=B1+V(size,size,0); mod=False
            pl=[]; il=[]; sl=[]; ql=[]
            for i,(cx,cy) in enumerate(pcen):
                if not pdone[i] and cx>=B1[0] and cx<B2[0] and cy>=B1[1] and cy<B2[1]: mod=True; pdone[i]=True; pl.append(i)
            for i,m in enumerate(imid):
                if _pt_in(m,B1,B2) and not idone[i]: mod=True; idone[i]=True; il.append(i)
            for i,m in enumerate(smid):
                if _pt_in(m,B1,B2) and not sdone[i]: mod=True; sdone[i]=True; sl.append(i)
            cl=[i for i,(t,lo,hi,pos) in enumerate(lights) if _squares(B1,B2,lo,hi) or t==3]
            for i,m in enumerate(qmid):
                if _pt_in(m,B1,B2) and not qdone[i]: mod=True; qdone[i]=True; ql.append(i)
            nip=[False]*len(pl); nii=[False]*len(il); nis=[False]*len(sl); niq=[False]*len(ql)
            nodes=[[None]*width for _ in range(width)]   # nodes[x1][y1]
            for y1 in range(width):
                for x1 in range(width):
                    n1=V(B1[0]+node*f32(x1),B1[1]+node*f32(y1),0); n2=V(B1[0]+node*f32(x1+1),B1[1]+node*f32(y1+1),0)
                    N=dict(mod=False,P=[],I=[],G=[],R=[],S=[],L=[],C=[],Q=[],pc=0,ic=0,igc=0,sc=0,lc=0,cc=0,qc=0)
                    for k,i in enumerate(pl):
                        cx,cy=pcen[i]
                        if not nip[k] and cx>=n1[0] and cx<n2[0] and cy>=n1[1] and cy<n2[1]: N['mod']=True; nip[k]=True; N['P'].append(i)
                    for k,i in enumerate(il):
                        if _pt_in(imid[i],n1,n2) and not nii[k]:
                            N['mod']=True; s=instances[i][2]
                            if s==1 and not N['G']: nii[k]=True; N['R'].append(i)
                            elif s==2 and not N['R']: nii[k]=True; N['G'].append(i)
                            elif s==0: nii[k]=True; N['I'].append(i)
                            elif s==-1: nii[k]=True
                    for k,i in enumerate(sl):
                        if _pt_in(smid[i],n1,n2) and not nis[k]: N['mod']=True; nis[k]=True; N['S'].append(i)
                    N['C']=[i for i in cl if _squares(n1,n2,lights[i][1],lights[i][2]) or lights[i][0]==3]; N['cc']=len(N['C'])
                    for k,i in enumerate(ql):
                        if _pt_in(qmid[i],n1,n2) and not niq[k]: N['mod']=True; niq[k]=True; N['Q'].append(i)
                    N['b1']=n1; N['b2']=n2; nodes[x1][y1]=N
            if False in nii:
                for k in range(len(il)):
                    if nii[k]: continue
                    for y1 in range(width):
                        for x1 in range(width):
                            if nii[k]: break
                            N=nodes[x1][y1]; s=instances[il[k]][2]
                            if s==1 and not N['G']: nii[k]=True; N['R'].append(il[k])
                            elif s==2 and not N['R']: nii[k]=True; N['G'].append(il[k])
            for y1 in range(width):
                for x1 in range(width):
                    N=nodes[x1][y1]; ms=False; b1=N['b1']; b2=N['b2']
                    def grow(idx,box):
                        nonlocal ms,b1,b2
                        if not ms: ms=True; b1,b2=box(idx[0])
                        for i in idx: lo,hi=box(i); b1=np.minimum(b1,lo); b2=np.maximum(b2,hi)
                    ib=lambda i:(instances[i][0],instances[i][1])
                    if N['P']: N['pc']=len(N['P']); grow(N['P'],lambda i:patches[i])
                    if N['I']: N['igc']=len(N['I'])+len(N['G']); N['ic']=len(N['I'])+len(N['R']); grow(N['I'],ib)
                    if N['G']: N['igc']=len(N['I'])+len(N['G']); N['ic']=len(N['I'])+len(N['R']); grow(N['G'],ib)
                    if N['R']: N['igc']=len(N['I'])+len(N['G']); N['ic']=len(N['I'])+len(N['R']); grow(N['R'],ib)
                    if N['S']: N['sc']=len(N['S']); grow(N['S'],lambda i:segments[i])
                    if N['Q']: N['qc']=len(N['Q']); grow(N['Q'],lambda i:particles[i])
                    b1=b1-V(50,50,50); b2=b2+V(50,50,50)
                    N['b1']=b1; N['b2']=b2; N['b3']=_lerp(b1,b2)
            tot=[sum(nodes[x1][y1][k] for y1 in range(width) for x1 in range(width)) for k in ('pc','igc','sc','lc','cc','qc')]
            M1=B1; M2=B2; first=True
            for y1 in range(width):
                for x1 in range(width):
                    N=nodes[x1][y1]
                    if N['mod']:
                        if first: first=False; M1=N['b1']; M2=N['b2']
                        else: M1=np.minimum(M1,N['b1']); M2=np.maximum(M2,N['b2'])
            if mod: used+=1
            cells[(x,y)]=dict(mod=mod,b1=M1,b2=M2,b3=_lerp(M1,M2),tot=tot,nodes=nodes)
    # WorldGridOrigin.Align
    lx=f32(math.floor(float(f32(W1[0]/size))))*size; ly=f32(math.floor(float(f32(W1[1]/size))))*size
    W1=V(lx,ly,W1[2]); W2=V(lx+f32(PX)*size,ly+f32(PY)*size,W2[2]); W3=(W1+W2)*f32(0.5)
    return _save(template[:4],W1,W2,W3,size,PX,PY,used,node,width,cells)

def _save(hdr,W1,W2,W3,size,PX,PY,used,node,width,cells):
    total=PX*PY; out=bytearray(hdr)
    out+=struct.pack('<9f',*W1,*W2,*W3)+struct.pack('<f5i',size,PX,PY,total,used,total-used)+struct.pack('<f2i',node,width,width*width)
    p0=len(out); out+=struct.pack('<i',p0+8); p1=len(out); out+=struct.pack('<i',(p1+4)+total*4)
    table_at=len(out); out+=bytes(4*total); offs=[]
    for y in range(PY):
        for x in range(PX):
            c=cells[(x,y)]
            if not c['mod']: offs.append(0); continue
            offs.append(len(out)); out+=_cell_bytes(c,width)
    struct.pack_into(f'<{total}i',out,table_at,*offs)
    return bytes(out)

def _cell_bytes(c,width):
    nb=width*width; b=bytearray(84+76*nb); tot=c['tot']
    struct.pack_into('<9f6h3i',b,0,*c['b1'],*c['b2'],*c['b3'],*tot,0,0,84)
    pos=len(b); lists={}
    def emit(total_i,cnt_key,items_fn,off_key):
        nonlocal pos
        if tot[total_i]==0: return 0
        start=pos
        for y1 in range(width):
            for x1 in range(width):
                N=c['nodes'][x1][y1]
                if N[cnt_key]!=0:
                    N[off_key]=pos
                    for i in items_fn(N): b.extend(struct.pack('<i',i)); pos+=4
        return start
    O=[emit(0,'pc',lambda N:N['P'],'po'),emit(1,'igc',lambda N:N['I']+N['G']+N['R'],'io'),emit(2,'sc',lambda N:N['S'],'so'),
       emit(3,'lc',lambda N:N['L'],'lo_'),emit(4,'cc',lambda N:N['C'],'co'),emit(5,'qc',lambda N:N['Q'],'qo')]
    struct.pack_into('<6i',b,60,*O)
    k=0
    for y1 in range(width):
        for x1 in range(width):
            N=c['nodes'][x1][y1]
            struct.pack_into('<9f8h6i',b,84+76*k,*N['b1'],*N['b2'],*N['b3'],N['pc'],N['ic'],N['igc'],N['sc'],N['lc'],N['cc'],N['qc'],0,
                             N.get('po',0),N.get('io',0),N.get('so',0),N.get('lo_',0),N.get('co',0),N.get('qo',0))
            k+=1
    return bytes(b)
