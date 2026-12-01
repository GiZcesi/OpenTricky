"""Instance sound list (.adl): port of SSX-Library's ADL generation (per instance with IncludeSound) and
ADLHandler.Save (sound blocks deduplicated with its exact first-candidate rule). Same bytes on PS2 and Xbox.
Garibaldi's hidden scenery is silent (Snowknife HideDonorInstances); its start-area markers keep their sounds."""
import struct, netsort

def read(d):
    n=struct.unpack_from('<I',d,8)[0]; out={}
    for i in range(n):
        h,o=struct.unpack_from('<iI',d,12+8*i)
        coll,cnt=struct.unpack_from('<iI',d,o); q=o+8; ext=[]
        for _ in range(cnt):
            u0,si=struct.unpack_from('<iI',d,q); q+=8; f=list(struct.unpack_from('<4f',d,q)); q+=16
            u6=0.0
            if u0!=3: u6=struct.unpack_from('<f',d,q)[0]; q+=4
            more=[0.0]*5
            if u0 in (1,2): more=list(struct.unpack_from('<5f',d,q)); q+=20
            ext.append(dict(U0=u0,SoundIndex=si,U2=f[0],U3=f[1],U4=f[2],U5=f[3],U6=u6,U7=more[0],U8=more[1],U9=more[2],U10=more[3],U11=more[4]))
        out.setdefault(h,dict(CollisonSound=coll,ExternalSounds=ext))
    return out

K=['U0','SoundIndex','U2','U3','U4','U5','U6','U7','U8','U9','U10','U11']
def write(hash_sounds):
    """hash_sounds: [(hash, {CollisonSound, ExternalSounds})] in instance order."""
    blocks=[]; which=[]
    for h,s in hash_sounds:
        idx=None
        for a,f in enumerate(blocks):
            if f['CollisonSound']==s['CollisonSound'] and len(f['ExternalSounds'])==len(s['ExternalSounds']):
                if not f['ExternalSounds']: idx=a; break
                same=all(all(x.get(k,0)==y.get(k,0) for k in K) for x,y in zip(f['ExternalSounds'],s['ExternalSounds']))
                idx=a if same else None
                break                      # ADLHandler.Save stops at the first block with matching counts
        if idx is None: blocks.append(s); idx=len(blocks)-1
        which.append(idx)
    b=bytearray(b'\x00\xcc\xcc\xcc'+struct.pack('<fi',1.0,len(hash_sounds))); b+=bytes(8*len(hash_sounds)); offs=[]
    for s in blocks:
        offs.append(len(b)); b+=struct.pack('<iI',s['CollisonSound'],len(s['ExternalSounds']))
        for e in s['ExternalSounds']:
            g=lambda k:e.get(k,0) or 0
            b+=struct.pack('<iI4f',g('U0'),g('SoundIndex'),g('U2'),g('U3'),g('U4'),g('U5'))
            if g('U0')!=3: b+=struct.pack('<f',g('U6'))
            if g('U0') in (1,2): b+=struct.pack('<5f',*(g(k) for k in ('U7','U8','U9','U10','U11')))
            elif g('U0') not in (0,3): raise ValueError(f"unknown sound type {g('U0')}")
    b+=b'\xff'
    for i,((h,_),w) in enumerate(zip(hash_sounds,which)): struct.pack_into('<iI',b,12+8*i,h,offs[w])
    return bytes(b)

def build(retail_adl,retail_hashes,retail_names,instances):
    """retail_hashes: instance hash per retail instance (from the Xbox course file's hash table)."""
    R=read(retail_adl); out=[]
    for h,n in zip(retail_hashes,retail_names):
        if n.lower().startswith('mdl_stagearea_') and h in R: out.append((h,R[h]))
    for I in instances:
        if I.get('IncludeSound') and I.get('Sounds') is not None:
            s=I['Sounds']; out.append((I.get('Hash',0),dict(CollisonSound=s.get('CollisonSound',0),ExternalSounds=s.get('ExternalSounds') or [])))
    return write(netsort.sort(out,lambda t:t[0]))   # SSX-Library sorts by hash (.NET List.Sort) before saving
