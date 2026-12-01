"""Per-prop light slots (instance bytes 124/128): game rule in docs/xbox-format-notes.md (0xFCC00).
choose(): the lights whose baked PS2 contribution (instance colours 2 and 3) matches their colour (EA's PS2 bake);
strongest(): the two local lights with the largest contribution at the prop centre under the game's attenuation."""
import struct,numpy as np
def lights_of(p,P):
    out=[]
    for i in range(P[7]):
        b=P[22]+92*i
        out.append(dict(i=i,t=struct.unpack_from('<I',p,b)[0],col=np.array(struct.unpack_from('<3f',p,b+16)),dir=np.array(struct.unpack_from('<3f',p,b+28)),
            pos=np.array(struct.unpack_from('<3f',p,b+40)),lo=np.array(struct.unpack_from('<3f',p,b+52)),hi=np.array(struct.unpack_from('<3f',p,b+64)),
            cone=struct.unpack_from('<f',p,b+76)[0],fall=struct.unpack_from('<I',p,b+80)[0]))
    return out
def contrib(L,ctr):
    v=np.linalg.norm(L['pos']-ctr)*0.01; a=1.0 if L['fall']==0 else 1.0/max(v,1e-3)**L['fall']
    if L['t']==1:
        to=ctr-L['pos']; n=np.linalg.norm(to)
        if n>0 and (to/n)@L['dir']<L['cone']: return 0.0
    return float(np.abs(L['col']).sum())*a
def choose(L,lo,hi,c2,c3):
    ctr=(lo+hi)/2; cand=[l for l in L if l['t'] in (1,2) and not ((l['hi']<lo).any() or (l['lo']>hi).any())]
    picks=[]
    for cc in (c2,c3):
        if not cc.any(): continue
        best=None
        for l in cand:
            if l['i'] in picks: continue
            col=l['col']; m=col!=0
            if not m.any(): continue
            r=cc[m]/col[m]
            if (r<=0).any() or np.ptp(r)>1e-3*abs(r.mean()) or (cc[~m]!=0).any(): continue
            # predicted contribution closest in log scale
            pr=contrib(l,ctr); err=abs(np.log(max(pr,1e-9))-np.log(abs(r.mean())))
            if best is None or err<best[0]: best=(err,l['i'])
        if best: picks.append(best[1])
    return picks
def strongest(L,lo,hi,k=2):
    ctr=(lo+hi)/2; cand=[(contrib(l,ctr),l['i']) for l in L if l['t'] in (1,2) and not ((l['hi']<lo).any() or (l['lo']>hi).any())]
    cand=[c for c in cand if c[0]>0]; cand.sort(key=lambda t:(-t[0],t[1])); return [i for _,i in cand[:k]]
