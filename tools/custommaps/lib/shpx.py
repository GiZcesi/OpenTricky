"""Writer for Xbox SHPX texture banks (.xsh)."""
import struct
FILL=b'Buy ERTS'
def _pad_to(buf,pos):
    gap=pos-len(buf)
    if gap>0: buf+= (FILL+b'\0'*gap)[:gap]
def write_bank(base,group,entries):
    """entries: list of dict(type, w, h, mips(int, extra levels), data(bytes), extra_records(list of bytes))
    group b'G295' (named) or b'G278' (indexed)."""
    n=len(entries); buf=bytearray(b'SHPX'+b'\0\0\0\0'+struct.pack('<I',n)+group)
    dirpos=len(buf); buf+=b'\0'*(8*n)
    offs=[]
    for i,e in enumerate(entries):
        pos=len(buf); pos+=(-(pos+16))%128; _pad_to(buf,pos); offs.append(pos)
        hdr16=struct.pack('<B',e['type'])+(16+len(e['data'])).to_bytes(3,'little')+struct.pack('<HHHHHH',e['w'],e['h'],0,0,0,(e['mips']<<12))
        buf+=hdr16+e['data']
        name=(base+(str(i) if i else '')).encode() if group==b'G295' else b''
        tail=e.get('extra_records',[])
        nxt=16 if tail else 0
        buf+=struct.pack('<B',0x70)+nxt.to_bytes(3,'little')+name.ljust(12,b'\0')[:12]
        for k,r in enumerate(tail): buf+=r
    for i,o in enumerate(offs):
        nm=(base[:4].encode() if group==b'G295' else f'{i:04d}'.encode())
        struct.pack_into('<4sI',buf,dirpos+8*i,nm,o)
    struct.pack_into('<I',buf,4,len(buf))
    return bytes(buf)
