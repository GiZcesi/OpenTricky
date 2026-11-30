import numpy as np, struct
def grids_for(a):
    # a[i][j] = coeff of u^i v^j ; sample u=c/7, v=r/7 for k=r*8+c
    A=np.array([[a[i][j] for j in range(4)] for i in range(4)])   # 4x4x3
    t=np.arange(8)/7.0
    U,V=np.meshgrid(t,t)            # V rows, U cols
    U=U.ravel(); V=V.ravel()
    pw=lambda x,n: x**n
    Du=sum(A[i,j]*(i*pw(U,i-1) if i else 0*U)[:,None]*pw(V,j)[:,None] for i in range(4) for j in range(4))
    Dv=sum(A[i,j]*pw(U,i)[:,None]*(j*pw(V,j-1) if j else 0*V)[:,None] for i in range(4) for j in range(4))
    N=np.cross(Du,Dv)
    return N,Du
def unit(x):
    l=np.linalg.norm(x,axis=1,keepdims=True); ok=(l[:,0]>1e-9); y=np.zeros_like(x); y[ok]=x[ok]/l[ok]; return y,ok
def uv_jac(raw):
    uv=[struct.unpack_from('<4f',raw,16+16*k)[:2] for k in range(4)]
    c=np.array([uv[k] for k in (2,0,3,1)])          # c0 (u0,v0) c1 (u0,v1) c2 (u1,v0) c3 (u1,v1)
    t=np.arange(8)/7.0; U,V=np.meshgrid(t,t); U=U.ravel()[:,None]; V=V.ravel()[:,None]
    dS_du=(c[2]-c[0])*(1-V)+(c[3]-c[1])*V           # d(tex)/du  (64x2)
    dS_dv=(c[1]-c[0])*(1-U)+(c[3]-c[2])*U           # d(tex)/dv
    return dS_du,dS_dv
def tex_tangents(Du,Dv,dS_du,dS_dv):
    a,b=dS_du[:,0],dS_dv[:,0]; c_,d=dS_du[:,1],dS_dv[:,1]   # J=[[a,b],[c,d]] maps (du,dv)->(ds,dt)
    det=a*d-b*c_; det[det==0]=1e-12
    Ts=(Du*d[:,None]-Dv*c_[:,None])/det[:,None]       # dP/ds
    Tt=(-Du*b[:,None]+Dv*a[:,None])/det[:,None]       # dP/dt
    return Ts,Tt
def patch_grids(a,raw):
    """normal, tangent (unnormalised) at the 8x8 vertices; u=c/7, v=r/7."""
    A=np.array([[a[i][j] for j in range(4)] for i in range(4)])
    t=np.arange(8)/7.0; U,V=np.meshgrid(t,t); U=U.ravel(); V=V.ravel()
    Du=sum(A[i,j]*((i*U**(i-1)) if i else 0*U)[:,None]*(V**j)[:,None] for i in range(4) for j in range(4))
    Dv=sum(A[i,j]*(U**i)[:,None]*((j*V**(j-1)) if j else 0*V)[:,None] for i in range(4) for j in range(4))
    N=np.cross(Du,Dv)
    dS_du,dS_dv=uv_jac(raw)
    a_,b_=dS_du[:,0],-dS_dv[:,0]; c_,d_=dS_du[:,1],-dS_dv[:,1]
    det=a_*d_-b_*c_; det[det==0]=1e-12
    T=(Du*d_[:,None]-Dv*c_[:,None])/det[:,None]
    return N,T
def patch_points(a):
    A=np.array([[a[i][j] for j in range(4)] for i in range(4)])
    t=np.arange(8)/7.0; U,V=np.meshgrid(t,t); U=U.ravel(); V=V.ravel()
    return sum(A[i,j]*(U**i)[:,None]*(V**j)[:,None] for i in range(4) for j in range(4))
def fd_normals(pts, mode='central'):
    G=pts.reshape(8,8,3)          # [r][c] ; c along u, r along v
    def d(axis):
        out=np.zeros_like(G)
        if axis==1:
            out[:,1:-1]=(G[:,2:]-G[:,:-2])/2; out[:,0]=G[:,1]-G[:,0]; out[:,-1]=G[:,-1]-G[:,-2]
        else:
            out[1:-1]=(G[2:]-G[:-2])/2; out[0]=G[1]-G[0]; out[-1]=G[-1]-G[-2]
        return out
    du=d(1); dv=d(0)
    return np.cross(du,dv).reshape(64,3), du.reshape(64,3), dv.reshape(64,3)
def robust_grids(a,raw,eps=1e-3):
    """Normal + tangent per vertex; at collapsed edges/points evaluate slightly inside the patch."""
    A=np.array([[a[i][j] for j in range(4)] for i in range(4)])
    t=np.arange(8)/7.0; U,V=np.meshgrid(t,t); U=U.ravel(); V=V.ravel()
    def ders(U,V):
        Du=sum(A[i,j]*((i*U**(i-1)) if i else 0*U)[:,None]*(V**j)[:,None] for i in range(4) for j in range(4))
        Dv=sum(A[i,j]*(U**i)[:,None]*((j*V**(j-1)) if j else 0*V)[:,None] for i in range(4) for j in range(4))
        return Du,Dv
    Du,Dv=ders(U,V); lu=np.linalg.norm(Du,axis=1); lv=np.linalg.norm(Dv,axis=1)
    bad=(np.minimum(lu,lv) < 1e-3*np.maximum(np.maximum(lu,lv),1e-9))
    if bad.any():
        Ui=np.clip(U,eps,1-eps); Vi=np.clip(V,eps,1-eps); Du2,Dv2=ders(Ui,Vi)
        Du[bad]=Du2[bad]; Dv[bad]=Dv2[bad]
    N=np.cross(Du,Dv)
    dS_du,dS_dv=uv_jac(raw)
    a_,b_=dS_du[:,0],-dS_dv[:,0]; c_,d_=dS_du[:,1],-dS_dv[:,1]
    det=a_*d_-b_*c_; det[det==0]=1e-12
    T=(Du*d_[:,None]-Dv*c_[:,None])/det[:,None]
    return N,T
def robust_full(a,raw,eps=1e-3):
    """returns N, T(=dP/ds), B(=dP/dt) at the 8x8 vertices (unnormalised)."""
    A=np.array([[a[i][j] for j in range(4)] for i in range(4)])
    t=np.arange(8)/7.0; U,V=np.meshgrid(t,t); U=U.ravel(); V=V.ravel()
    def ders(U,V):
        Du=sum(A[i,j]*((i*U**(i-1)) if i else 0*U)[:,None]*(V**j)[:,None] for i in range(4) for j in range(4))
        Dv=sum(A[i,j]*(U**i)[:,None]*((j*V**(j-1)) if j else 0*V)[:,None] for i in range(4) for j in range(4))
        return Du,Dv
    Du,Dv=ders(U,V); lu=np.linalg.norm(Du,axis=1); lv=np.linalg.norm(Dv,axis=1)
    bad=(np.minimum(lu,lv) < 1e-3*np.maximum(np.maximum(lu,lv),1e-9))
    if bad.any():
        Du2,Dv2=ders(np.clip(U,eps,1-eps),np.clip(V,eps,1-eps)); Du[bad]=Du2[bad]; Dv[bad]=Dv2[bad]
    dS_du,dS_dv=uv_jac(raw)
    a_,b_=dS_du[:,0],-dS_dv[:,0]; c_,d_=dS_du[:,1],-dS_dv[:,1]
    det=a_*d_-b_*c_; det[det==0]=1e-12
    T=(Du*d_[:,None]-Dv*c_[:,None])/det[:,None]; B=(-Du*b_[:,None]+Dv*a_[:,None])/det[:,None]
    return np.cross(Du,Dv),T,B
def fd_derivs(pts, mode):
    G=pts.reshape(8,8,3)
    def d(axis):
        H=G if axis==1 else G.transpose(1,0,2)
        out=np.zeros_like(H)
        if mode=='central':
            out[:,1:-1]=(H[:,2:]-H[:,:-2])/2; out[:,0]=H[:,1]-H[:,0]; out[:,-1]=H[:,-1]-H[:,-2]
        elif mode=='central2':
            out[:,1:-1]=(H[:,2:]-H[:,:-2])/2; out[:,0]=(-3*H[:,0]+4*H[:,1]-H[:,2])/2; out[:,-1]=(3*H[:,-1]-4*H[:,-2]+H[:,-3])/2
        elif mode=='forward':
            out[:,:-1]=H[:,1:]-H[:,:-1]; out[:,-1]=H[:,-1]-H[:,-2]
        elif mode=='backward':
            out[:,1:]=H[:,1:]-H[:,:-1]; out[:,0]=H[:,1]-H[:,0]
        return out if axis==1 else out.transpose(1,0,2)
    return d(1).reshape(64,3)*7, d(0).reshape(64,3)*7
def tangent_from(du,dv,raw):
    dS_du,dS_dv=uv_jac(raw)
    a_,b_=dS_du[:,0],-dS_dv[:,0]; c_,d_=dS_du[:,1],-dS_dv[:,1]; det=a_*d_-b_*c_; det[det==0]=1e-12
    return (du*d_[:,None]-dv*c_[:,None])/det[:,None]
