import struct,sys
def entries(d):
    m=d[:4]
    if m in (b'BIGF',b'BIG4'):
        n,hs=struct.unpack(">II",d[8:16]); o=16; out=[]
        for i in range(n):
            off,sz=struct.unpack(">II",d[o:o+8]); o+=8; e=d.index(b'\0',o); out.append((d[o:e].decode('latin1'),off,sz)); o=e+1
        return m.decode(),out
    if d[:2]==b'\xc0\xfb':
        hs,n=struct.unpack(">HH",d[2:6]); o=6; out=[]
        for i in range(n):
            off=int.from_bytes(d[o:o+3],'big'); sz=int.from_bytes(d[o+3:o+6],'big'); o+=6; e=d.index(b'\0',o); out.append((d[o:e].decode('latin1'),off,sz)); o=e+1
        return 'c0fb',out
    return d[:8].hex(),[]
