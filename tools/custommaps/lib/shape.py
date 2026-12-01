import struct
def bank(d):
    magic=d[:4]; n=struct.unpack_from('<I',d,8)[0]; grp=d[12:16]; ents=[]
    for i in range(n):
        name=d[16+8*i:20+8*i].decode('latin1'); off=struct.unpack_from('<I',d,20+8*i)[0]
        ents.append((name,off))
    out=[]
    for i,(name,off) in enumerate(ents):
        end=ents[i+1][1] if i+1<len(ents) else len(d)
        h=struct.unpack_from('<I4H',d,off); typ=h[0]&0xFF; blk=h[0]>>8
        out.append(dict(name=name,off=off,end=end,type=typ,block=blk,w=h[1],h=h[2],raw=d[off:end]))
    return magic,grp,out
