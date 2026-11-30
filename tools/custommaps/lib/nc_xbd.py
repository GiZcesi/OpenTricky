"""Read the sections of a retail Xbox course file (.xbd). Layout as written by xbdwriter.write_xbd."""
import struct
COUNT_NAMES=['start','patch','secA_n','secB_n','inst','pinst','mat','mblk','light','spl','seg','flip','model','pmodel','tex','c15','c16','pal','c18']
OFF_NAMES=['patch','secA','secB','inst','pinst','mat','mblk','light','spl','seg','flip','mptr','model','pmptr','pmodel','o15','o16','hash','pal']

class XBD:
    def __init__(s,d):
        assert d[:4]==bytes.fromhex('00181e02'),'not an Xbox course file'
        s.d=d; v=struct.unpack_from('<19I19I',d,4)
        s.n=dict(zip(COUNT_NAMES,v[:19])); s.off=dict(zip(OFF_NAMES,v[19:]))
    def materials(s):
        return [s.d[s.off['mat']+72*i:s.off['mat']+72*i+72] for i in range(s.n['mat'])]
    def material_blocks(s):
        q=s.off['mblk']; out=[]
        for _ in range(s.n['mblk']):
            k=struct.unpack_from('<I',s.d,q)[0]; out.append(list(struct.unpack_from(f'<{k}I',s.d,q+4))); q+=4+4*k
        return out
    def flipbooks(s):
        q=s.off['flip']; out=[]
        for _ in range(s.n['flip']):
            k=struct.unpack_from('<I',s.d,q)[0]; out.append(list(struct.unpack_from(f'<{k}I',s.d,q+4))); q+=4+4*k
        return out
