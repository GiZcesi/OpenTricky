"""Xbox terrain direction palette (header count [18] = 4098, last .xbd section).

Rule found 2026-11-29: the 4098 unit vectors are the vertices of an octahedron subdivided 5 times, each new
vertex = normalise(midpoint of its edge), sorted by (x, y, z). Every retail entry is reproduced to within
1.2e-7 (one float32 ulp); 650/4098 entries are bit-identical. The ulp differences change the sort order of a few
near-equal entries, so the table is not byte-identical to retail. Classification: RENDER-EQUIVALENT.
The table is identical on all 12 retail courses. A converter may use the retail table read from the user's own
Xbox disc instead (byte-exact); the grids it writes must then be matched against that same table.
"""
import numpy as np
def direction_palette(levels=5):
    V=[np.array(v,float) for v in [(1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1)]]
    F=[(0,2,4),(2,1,4),(1,3,4),(3,0,4),(2,0,5),(1,2,5),(3,1,5),(0,3,5)]
    for _ in range(levels):
        cache={}; NF=[]
        def mid(a,b):
            k=(min(a,b),max(a,b))
            if k not in cache:
                m=V[a]+V[b]; V.append(m/np.sqrt((m*m).sum())); cache[k]=len(V)-1
            return cache[k]
        for a,b,c in F:
            ab,bc,ca=mid(a,b),mid(b,c),mid(c,a); NF+=[(a,ab,ca),(b,bc,ab),(c,ca,bc),(ab,bc,ca)]
        F=NF
    P=np.array(V,dtype='<f4'); return P[np.lexsort((P[:,2],P[:,1],P[:,0]))]
