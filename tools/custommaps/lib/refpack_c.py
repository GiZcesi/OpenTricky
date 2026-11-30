"""RefPack (EA 0x10FB) compressor.  Greedy LZ77 with 3-byte hash chains; output is decoded by refpack.unpack.
Commands (as decoded by refpack.py): 2-byte copy len 3-10 dist<=1024, 3-byte len 4-67 dist<=16384,
4-byte len 5-1028 dist<=131072; literal runs of 4..112 (multiple of 4); stop code carries 0-3 literals."""
def compress(data, chain=24):
    n=len(data); assert n<1<<24,'RefPack 0x10FB header holds a 24-bit size'
    out=bytearray(b'\x10\xfb'+n.to_bytes(3,'big')); heads={}; prev=[0]*n if n else []
    lit=0; i=0; mv=memoryview(data)
    def flush_lits(upto):          # emit literal runs so that <=3 remain pending
        nonlocal lit
        while upto-lit>=4:
            k=min((upto-lit)&~3,112); out.append(0xE0+((k-4)>>2)); out.extend(data[lit:lit+k]); lit+=k
    def insert(p):
        if p+2<n:
            h=data[p]|data[p+1]<<8|data[p+2]<<16; prev[p]=heads.get(h,-1); heads[h]=p
    while i<n:
        best_l=0; best_d=0
        if i+2<n:
            h=data[i]|data[i+1]<<8|data[i+2]<<16; p=heads.get(h,-1); c=chain; maxl=min(1028,n-i)
            while p>=0 and c>0:
                d=i-p
                if d>131072: break
                if data[p+best_l:p+best_l+1]==data[i+best_l:i+best_l+1] if best_l<maxl else False:
                    l=0
                    while l<maxl and data[p+l]==data[i+l]: l+=1
                    if l>best_l and (l>=5 or (l>=4 and d<=16384) or (l>=3 and d<=1024)):
                        best_l,best_d=l,d
                        if l==maxl: break
                p=prev[p]; c-=1
        if best_l:
            flush_lits(i); k=i-lit; dd=best_d-1; l=best_l
            if l<=10 and best_d<=1024:
                out+=bytes([((dd>>8)<<5)|((l-3)<<2)|k, dd&0xFF])
            elif l<=67 and best_d<=16384:
                out+=bytes([0x80|(l-4), (k<<6)|(dd>>8), dd&0xFF])
            else:
                L=l-5; out+=bytes([0xC0|((dd>>16)<<4)|((L>>8)<<2)|k, (dd>>8)&0xFF, dd&0xFF, L&0xFF])
            out.extend(data[lit:i]); lit=i+l
            for q in range(i,i+l): insert(q)
            i+=l
        else:
            insert(i); i+=1
    flush_lits(n); k=n-lit; out.append(0xFC|k); out.extend(data[lit:n])
    return bytes(out)
