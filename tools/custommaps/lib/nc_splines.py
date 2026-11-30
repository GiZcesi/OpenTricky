"""Lights, splines and spline segments of a custom course, as PS2-layout records (the Xbox conversion of these
records is xbdwriter.convert_lights / convert_segments). Port of SSX-Library TrickyLevelInterface (rebuild
splines / lights) and PBDHandler (write), with BezierUtil's arc length and coefficient fit in float32."""
import struct, math, numpy as np
f32=np.float32

def light_record(L):
    return struct.pack('<IIfI15ffIfI',L['Type'],L.get('SpriteRes',0),L.get('UnknownFloat1',0),L.get('UnknownInt1',0),
        *L['Colour'],*L['Direction'],*L['Position'],*L['LowestXYZ'],*L['HighestXYZ'],
        L.get('UnknownFloat2',0),L.get('UnknownInt2',0),L.get('UnknownFloat3',0),L.get('UnknownInt3',0))

def _v(p): return np.array(p,f32)

def _point(R,t):
    t=f32(t); u=f32(1)-t; tt=t*t; uu=u*u; uuu=uu*u; ttt=tt*t
    p=uuu*R[0]
    p=p+(f32(3)*uu*t)*R[1]
    p=p+(f32(3)*u*tt)*R[2]
    p=p+ttt*R[3]
    return p

def coefficients(R,samples=200):
    """BezierUtil.CalcCoefficients: arc length and a cubic fit t(length in metres), single precision."""
    ts=[f32(i)/f32(samples-1) for i in range(samples)]
    pts=[_point(R,t) for t in ts]
    total=f32(0); d=[f32(0)]
    for i in range(1,samples):
        dx=pts[i][0]-pts[i-1][0]; dy=pts[i][1]-pts[i-1][1]; dz=pts[i][2]-pts[i-1][2]
        total=f32(total+f32(math.sqrt(f32(f32(dx*dx+dy*dy)+dz*dz)))); d.append(total)
    L=[x*f32(0.01) for x in d]
    sx=sx2=sx3=sx4=sx5=sx6=sy=sxy=sx2y=sx3y=f32(0)
    for x,y in zip(L,ts):
        x2=x*x; x3=x2*x
        sx+=x; sx2+=x2; sx3+=x3; sx4+=x2*x2; sx5+=x3*x2; sx6+=x3*x3
        sy+=y; sxy+=x*y; sx2y+=x2*y; sx3y+=x3*y
    n=f32(len(L))
    A=[[sx6,sx5,sx4,sx3],[sx5,sx4,sx3,sx2],[sx4,sx3,sx2,sx],[sx3,sx2,sx,n]]; B=[sx3y,sx2y,sxy,sy]
    for i in range(4):
        piv=A[i][i]
        for j in range(i,4): A[i][j]=A[i][j]/piv
        B[i]=B[i]/piv
        for k in range(i+1,4):
            fac=A[k][i]
            for j in range(i,4): A[k][j]=A[k][j]-fac*A[i][j]
            B[k]=B[k]-fac*B[i]
    u=[f32(0)]*4
    for i in range(3,-1,-1):
        s=f32(0)
        for j in range(i+1,4): s=s+A[i][j]*u[j]
        u[i]=B[i]-s
    return total,u

SEG_U32=4311823   # PS2 value; xbdwriter.convert_segments rewrites it for the Xbox

def build(splines):
    """-> (spline bytes (PS2 layout, 40 bytes each), segment bytes (128 each), n_splines, n_segments)"""
    sp=[]; sg=[]; pos=0
    for i,S in enumerate(splines):
        segs=S['Segments']; lo_s=hi_s=None; prev=f32(0)
        for a,seg in enumerate(segs):
            R=[_v(p) for p in seg['Points'][:4]]
            three=f32(3)
            M0=R[0]; M1=(R[1]-R[0])*three; M2=(R[2]-R[1])*three-M1; M3=R[3]-M2-M1-M0
            length,c=coefficients(R)
            lo=np.minimum.reduce(R); hi=np.maximum.reduce(R)
            lo_s=lo if lo_s is None else np.minimum(lo_s,lo); hi_s=hi if hi_s is None else np.maximum(hi_s,hi)
            sg.append(struct.pack('<4f4f4f4f4f3i3f3f2fi',*M3,0,*M2,0,*M1,0,*M0,1,*c,
                -1 if a==0 else pos-1, -1 if a==len(segs)-1 else pos+1, i, *lo,*hi, length, prev, SEG_U32))
            prev=f32(prev+length); pos+=1
        sp.append(struct.pack('<3f3f4i',*lo_s,*hi_s,0,len(segs),pos-len(segs),-1))
    return b''.join(sp),b''.join(sg),len(sp),pos
