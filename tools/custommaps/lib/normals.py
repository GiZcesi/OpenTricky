import struct,math
M=[[1,0,0,0],[1,1/3,0,0],[1,2/3,1/3,0],[1,1,1,1]]
def coeffs(raw):  # a[i][j] = coefficient of u^i v^j  (from secA analysis)
    a=[[None]*4 for _ in range(4)]
    for k in range(16):
        r,c=divmod(k,4); a[3-r][3-c]=struct.unpack_from('<3f',raw,80+16*k)
    return a
def deriv(a,u,v):
    P=[0,0,0];Du=[0,0,0];Dv=[0,0,0]
    for i in range(4):
        for j in range(4):
            c=a[i][j]
            for t in range(3):
                P[t]+=c[t]*u**i*v**j
                if i: Du[t]+=c[t]*i*u**(i-1)*v**j
                if j: Dv[t]+=c[t]*j*u**i*v**(j-1)
    return P,Du,Dv
def norm(x):
    l=math.sqrt(sum(t*t for t in x)) or 1; return [t/l for t in x]
def cross(a,b): return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
def nearest(pal,v):
    best=-2;bi=0
    for i,p in enumerate(pal):
        d=p[0]*v[0]+p[1]*v[1]+p[2]*v[2]
        if d>best: best=d;bi=i
    return bi,best
