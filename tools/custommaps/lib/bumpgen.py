import numpy as np
def lum_raw(rgba): return rgba[...,:3].astype(float)@[0.299,0.587,0.114]
def bump_normals(L,k,wrap=True):
    gx=(np.roll(L,-1,1)-L) if wrap else np.diff(L,axis=1,append=L[:,-1:])
    gy=(np.roll(L,-1,0)-L) if wrap else np.diff(L,axis=0,append=L[-1:])
    V=np.stack([-k*gx,-k*gy,np.ones_like(L)],-1); return V/np.linalg.norm(V,axis=-1,keepdims=True)
