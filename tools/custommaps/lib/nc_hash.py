"""The course file's hash table (instance and light name hashes -> index), as PBDHandler writes it.
Retail Garibaldi's instance entries are read from the Xbox file; the export's are appended; both lists are
sorted by hash with .NET's (unstable) sort so ties come out as in Snowknife's build."""
import struct, netsort

def retail_instance_hashes(xbd):
    d=xbd.d; h=xbd.off['hash']; H=struct.unpack_from('<13I',d,h)
    return [struct.unpack_from('<iI',d,h+H[4]+8*i) for i in range(H[3])]

def build(xbd,instances,lights,inst_base):
    inst=netsort.sort(retail_instance_hashes(xbd)+[(I.get('Hash',0),inst_base+j) for j,I in enumerate(instances)],lambda t:t[0])
    lig=netsort.sort([(L.get('Hash',0),i) for i,L in enumerate(lights)],lambda t:t[0])
    o_i=52; o_l=o_i+8*len(inst); end=o_l+8*len(lig)
    body=b''.join(struct.pack('<iI',*t) for t in inst)+b''.join(struct.pack('<iI',*t) for t in lig)
    return struct.pack('<13I',end,0,o_i,len(inst),o_i,0,o_l,len(lig),o_l,0,end,0,end)+body
