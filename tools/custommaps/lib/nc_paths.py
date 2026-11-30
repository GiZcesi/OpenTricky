"""AI paths (.aip, race/freeride) and Show Off paths (.sop) from the export's AIP.json / SOP.json: port of
Snowknife's EnsureSixStartPaths/FillPathEvents and SSX-Library's AIP/SOP generation + AIPSOPHandler.SaveAIPSOP.
Same bytes on PS2 and Xbox."""
import struct, math, copy, numpy as np
f32=np.float32

def ensure_six(root):
    paths=root['AIPaths']; starts=root.get('StartPosList') or []
    valid=[];vi=[]
    for t in starts:
        i=t if isinstance(t,int) else -1
        if 0<=i<len(paths): valid.append(paths[i]); vi.append(i)
    fallback=valid[0] if valid else paths[0]
    if not root.get('RaceLines'): root['RaceLines']=[copy.deepcopy(fallback)]
    if len(starts)==6 and len(valid)==6: return
    if len(valid)>=6: root['StartPosList']=vi[:6]; return
    if not valid: valid=[fallback]
    root['AIPaths']=[copy.deepcopy(valid[i%len(valid)]) for i in range(6)]+[copy.deepcopy(p) for p in paths]
    root['StartPosList']=list(range(6))

def _vectors(points):
    out=[]
    for x,y,z in points:
        x,y,z=f32(x),f32(y),f32(z)
        d=f32(math.sqrt(float(f32(float(x)**2+float(y)**2))))
        if d<=0: continue
        out.append(struct.pack('<4f',x/d,y/d,z/d,d))
    return b''.join(out)

def _bounds(pos,points):
    c=np.array(pos,f32); lo=c.copy(); hi=c.copy()
    for p in [(0,0,0)]+list(points):
        c=(c+np.array(p,f32)).astype(f32); lo=np.minimum(lo,c); hi=np.maximum(hi,c)
    return lo,hi

def _events(p): return b''.join(struct.pack('<iiff',e['EventType'],e['EventValue'],e['EventStart'],e['EventEnd']) for e in p.get('PathEvents') or [])

def write(root):
    root=copy.deepcopy(root); ensure_six(root)
    for k in ('AIPaths','RaceLines'):
        for p in root.get(k) or []: p.setdefault('PathEvents',[])
    b=bytearray(16); sp=root['StartPosList']
    b+=struct.pack(f'<ii{len(sp)}i',len(root['AIPaths']),len(sp),*sp)
    for p in root['AIPaths']:
        pts=[(0,0,0)]+[tuple(r) for r in p['PathPoints']]; v=_vectors(pts); lo,hi=_bounds(p['PathPos'],[tuple(r) for r in p['PathPoints']])
        b+=struct.pack('<7i',2,100,4,p.get('U3',0),101,4,1 if p.get('Respawnable') else 0)
        b+=struct.pack('<ii',len(v)//16,len(p['PathEvents']))+struct.pack('<3f',*p['PathPos'])+struct.pack('<3f',*lo)+struct.pack('<3f',*hi)+v+_events(p)
    race_off=len(b)-16
    b+=struct.pack('<i',1); at=len(b); b+=bytes(4); b+=struct.pack('<ii',len(root['RaceLines']),0)
    for p in root['RaceLines']:
        pts=[(0,0,0)]+[tuple(r) for r in p['PathPoints']]; v=_vectors(pts); lo,hi=_bounds(p['PathPos'],[tuple(r) for r in p['PathPoints']])
        b+=struct.pack('<iiif',1,0,4,p.get('DistanceToFinish',0))
        b+=struct.pack('<ii',len(v)//16,len(p['PathEvents']))+struct.pack('<3f',*p['PathPos'])+struct.pack('<3f',*lo)+struct.pack('<3f',*hi)+v+_events(p)
    struct.pack_into('<i',b,at,len(b)-at-4)
    b[0:16]=b'\x0a'*4+struct.pack('<iii',2,0,race_off)
    return bytes(b)
