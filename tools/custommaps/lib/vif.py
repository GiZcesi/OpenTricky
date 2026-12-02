import struct
UNPACK_NAMES={0:'S-32',1:'S-16',2:'S-8',4:'V2-32',5:'V2-16',6:'V2-8',8:'V3-32',9:'V3-16',10:'V3-8',12:'V4-32',13:'V4-16',14:'V4-8',15:'V4-5'}
def vif_stream(d,pos,end):
    """yield (offset, cmd, num, imm, payload bytes) for VIF codes from pos to end."""
    while pos+4<=end:
        imm,num,cmd=struct.unpack_from('<HBB',d,pos); c=cmd&0x7F; pos0=pos; pos+=4
        if 0x60<=c<=0x7F:
            vn=(c>>2)&3; vl=c&3; n=num or 256
            bits=(32>>vl)*(vn+1); size=((bits*n+31)//32)*4
            yield pos0,c,n,imm,d[pos:pos+size]; pos+=size
        elif c==0x50 or c==0x51:  # DIRECT / DIRECTHL
            size=(imm or 65536)*16; yield pos0,c,num,imm,d[pos:pos+size]; pos+=size
        elif c==0x20: yield pos0,c,num,imm,d[pos:pos+4]; pos+=4      # STMASK
        elif c==0x30 or c==0x31: yield pos0,c,num,imm,d[pos:pos+16]; pos+=16   # STROW/STCOL
        elif c==0x4A: size=num*8 or 2048; yield pos0,c,num,imm,d[pos:pos+size]; pos+=size  # MPG
        else: yield pos0,c,num,imm,b''
