def unpack(s):
    p=0; flags=s[0]<<8|s[1]; p=2
    if flags&0x8000: p+=4
    size=int.from_bytes(s[p:p+3],'big') if not flags&0x8000 else None
    if size is None: size=int.from_bytes(s[p-4+0:p],'big')
    p+=3 if not flags&0x8000 else 0
    if flags&0x0100: p+=3
    o=bytearray()
    while p<len(s):
        b0=s[p]
        if b0<0x80:
            b1=s[p+1];p+=2;n=b0&3;o+=s[p:p+n];p+=n;l=((b0&0x1c)>>2)+3;d=((b0&0x60)<<3)+b1+1
        elif b0<0xC0:
            b1,b2=s[p+1],s[p+2];p+=3;n=b1>>6;o+=s[p:p+n];p+=n;l=(b0&0x3f)+4;d=((b1&0x3f)<<8)+b2+1
        elif b0<0xE0:
            b1,b2,b3=s[p+1:p+4];p+=4;n=b0&3;o+=s[p:p+n];p+=n;l=((b0&0x0c)<<6)+b3+5;d=((b0&0x10)<<12)+(b1<<8)+b2+1
        elif b0<0xFC:
            n=((b0&0x1f)<<2)+4;p+=1;o+=s[p:p+n];p+=n;continue
        else:
            n=b0&3;p+=1;o+=s[p:p+n];break
        for i in range(l): o.append(o[-d])
    return bytes(o)
