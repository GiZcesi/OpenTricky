"""Course logic (.ssf, PS2 layout) for a custom course, straight from a Slopesmith export on top of the retail
Garibaldi Xbox logic file. Mirrors what Snowknife's build does (level extract -> HideDonorInstances ->
AuthoredEffects.Compile -> CanonicalMapProps.Append -> SSX-Library SSFGenerate -> DropDanglingSplineNodes ->
CourseCollision.Repair -> CourseStartLights.Retarget), on the binary file directly:
  * effect slots, physics bodies, effect graphs and functions: Garibaldi's, byte for byte, then the export's
    attached effect slots/graphs appended;
  * per-instance object properties, collision models and instance-state table: rebuilt for every instance,
    Garibaldi's (hidden, except the start-area markers) then the export's, deduplicated as SSFGenerate does;
  * spline table: the export's splines."""
import struct, os, re, json, math, numpy as np
import nc_ssf, nc_effects
from mapfile import map_instances
f32=np.float32

# ---------------------------------------------------------------- retail instance fields from the retail file
def _flags(v,u241,uvs,bounce,coll):
    return (1 if v else 0)|(32 if coll else 0)|(128 if bounce else 0)|(4096 if u241 else 0)|(8192 if uvs else 0)

def retail_rows(R,names):
    """One row per retail instance, as SSX-Library's extract would have it (only the five flag bits survive)."""
    rows=[]
    for i,st in enumerate(R.states):
        u0,bnc,u2,fl,surf,mode,idx,fx,u8=struct.unpack('<ffHHihhhh',R.props[st])
        row=dict(U0=u0,Bounce=bnc,U2=u2,Visable=bool(fl&1),PlayerCollision=bool(fl&32),PlayerBounce=bool(fl&128),
                 U241=bool(fl&4096),UVScroll=bool(fl&8192),Surface=surf,Mode=mode,Fx=fx,U8=u8,
                 Physics=idx if mode==3 else -1, Coll=[('R',idx,j) for j in range(len(R.collision[idx]))] if mode!=3 and idx>=0 else [])
        if not names[i].lower().startswith('mdl_stagearea_'):     # HideDonorInstances
            row.update(Visable=False,PlayerCollision=False,PlayerBounce=False,Mode=0,Coll=[],Fx=-1,Physics=-1)
        rows.append(row)
    return rows

# ---------------------------------------------------------------- authored effects (AuthoredEffects.Compile)
def sanitize_group(n): return ''.join(c if (c.isalnum() or c in '_-') else '_' for c in n) or 'Prop'
def _strip(v):
    if isinstance(v,dict): return {k:_strip(x) for k,x in v.items() if x is not None}
    if isinstance(v,list): return [_strip(x) for x in v]
    return v

def compile_effects(doc,R_effects,R_slots,R_functions,n_splines):
    """-> (new effect records lists appended, new slot records appended, functions list, wiring)."""
    ext=(doc.get('extensions') or {}).get('slopesmith') or {}
    att=ext.get('attachments') or []; baked=ext.get('bakedGroups')
    effects=list(R_effects); slots=list(R_slots); functions=list(R_functions)
    if not att or baked is None: return effects,slots,functions,{}
    for t in ('graphs','functions'):
        for o in doc.get(t) or []: o['nodes']=[n for n in o.get('nodes') or [] if n.get('mainType')!=12]   # StripHudText
    graphs={g['id']:g for g in doc.get('graphs') or [] if 'id' in g}
    funcs={f['id']:f for f in doc.get('functions') or [] if 'id' in f}
    splres={s['id']:s for s in doc.get('splines') or [] if 'id' in s}
    gidx={}; fidx={}; sidx={}; wiring={}
    def has(graph,pred):
        return any(pred(n) for n in graph.get('nodes') or [])
    uvs=lambda n:n.get('mainType')==0 and ((n.get('payload') or {}).get('type0') or {}).get('SubType') in (10,19)
    mover=lambda n:n.get('mainType')==2 and ((n.get('payload') or {}).get('type2') or {}).get('SubType')==1 or n.get('mainType')==25
    def compile_nodes(gid,graph):
        out=[]
        if has(graph,lambda n:n.get('mainType')==2 and ((n.get('payload') or {}).get('type2') or {}).get('SubType')==1):
            raise ValueError(f'{gid}: spline-mover effects are not supported yet')
        for n in graph.get('nodes') or []:
            mt=n['mainType']; p=json.loads(json.dumps(n['payload'])); refs=n.get('references') or {}
            for k,v in refs.items():
                if v is not None and k!='spline': raise ValueError(f'{gid}: node references {k} (hops/teleports/calls) not supported yet')
            if isinstance(refs.get('spline'),str):
                r=splres.get(refs['spline']); si=r.get('originalIndex') if r else None
                if si is None or not (0<=si<n_splines): raise ValueError(f'{gid}: unresolved spline reference')
                if mt==25: p['Spline']['SplineIndex']=si
                else: raise ValueError(f'{gid}: spline reference on MainType {mt}')
            e={'MainType':mt}; e.update({k:_strip(v) for k,v in p.items() if v is not None})
            out.append(nc_effects.encode(e))
        return out
    def add_graph(gid):
        if gid in gidx: return gidx[gid]
        effects.append(compile_nodes(gid,graphs[gid])); gidx[gid]=len(effects)-1; return gidx[gid]
    keys=['persistent','collision','slot3','slot4','trigger','slot6','slot7']
    def add_slot(sid):
        if sid in sidx: return sidx[sid]
        slot=next(s for s in doc['slots'] if s.get('id')==sid); c=slot.get('circumstances') or {}
        vals=[]; w=dict(slot=None,uvs=False,coll=False)
        for k in keys:
            g=c.get(k); vals.append(add_graph(g) if g else -1)
            if g:
                if k=='collision': w['coll']=True
                w['uvs']|=has(graphs[g],uvs)
        slots.append(struct.pack('<7i',*vals)); w['slot']=len(slots)-1; sidx[sid]=w; return w
    for a in att:
        if a.get('enabled') is False: continue
        groups=[g for g in baked.get(a['target']['id']) or [] if g]
        if not groups: continue
        w=add_slot(a['slot'])
        for g in groups: wiring.setdefault(sanitize_group(g),w)
    return effects,slots,functions,wiring

# ---------------------------------------------------------------- collision meshes from OBJ (objSSFHandler.LoadModel)
def load_collision_obj(path):
    V=[];N=[];faces=[]
    for line in open(path,encoding='utf-8',errors='replace'):
        s=line.split()
        if line.startswith('v '): V.append((f32(s[1]),f32(s[2]),f32(s[3]),f32(1)))
        elif line.startswith('vn '): N.append((f32(s[1]),f32(s[2]),f32(s[3]),f32(0)))
        elif line.startswith('f '):
            fv=[]
            for tok in s[1:4]:
                parts=tok.split('/'); v=int(parts[0])-1; n=int(parts[2])-1 if len(parts)>2 and parts[2] else -1; fv.append((v,n))
            faces.append(fv)
    idx=[]; norms=[]
    for (a,na),(b,_),(c,_) in faces:
        if 0<=na<len(N): n=N[na]
        else:
            P=lambda k:np.array(V[k][:3],f32); u=P(b)-P(a); w=P(c)-P(a); cr=np.cross(u,w).astype(f32)
            l=f32(math.sqrt(float(f32(cr[0]*cr[0]+cr[1]*cr[1]+cr[2]*cr[2])))); n=tuple(cr/l)+(f32(0),)
        norms.append(n); idx+=[a,b,c]
    return idx,np.array(V,'<f4').tobytes(),np.array(norms,'<f4').tobytes()

def usable(idx,v,n,f):
    a,b,c=idx[3*f:3*f+3]; nv=len(v)//16
    if not (0<=a<nv and 0<=b<nv and 0<=c<nv): return False
    N=np.frombuffer(n,'<f4',4,16*f)
    if not np.isfinite(N[3]): return False
    l=f32(N[0]*N[0]+N[1]*N[1]+N[2]*N[2])
    if not (np.isfinite(l) and l>0): return False
    P=lambda k:np.frombuffer(v,'<f4',3,16*k)
    cr=np.cross(P(b)-P(a),P(c)-P(a)).astype(f32); l=f32(cr[0]*cr[0]+cr[1]*cr[1]+cr[2]*cr[2])
    return bool(np.isfinite(l) and l>0)

def repair(models):
    """CourseCollision.Repair on one pointer's parts: drop unusable faces, then empty parts."""
    out=[]
    for idx,v,n in models:
        keep=[f for f in range(len(n)//16) if usable(idx,v,n,f)]
        if not keep: continue
        out.append(([i for f in keep for i in idx[3*f:3*f+3]],v,b''.join(n[16*f:16*f+16] for f in keep)))
    return out

# ---------------------------------------------------------------- the build
START_LIGHT=re.compile(r'^(?:(?:Prop(?:Ghost)?|Model(?:Solid)?|Import(?:Solid)?)_\d+_)?Mdl_StartLights(?:_\d+)?$',re.I)

def same_course(src,target='TRICKY_GARI'):
    p=src.split(':')
    return len(p)>=3 and p[0] in ('asset1','asset2') and p[2].upper()==target

def build(export_dir,retail_xsf,retail_map,models,materials,repair_collision=False,retarget_start_lights=False):
    """Defaults reproduce the build already tested in game; the conversion step then fixes collision faces and
    retargets the start lights (ssfconv). repair_collision/retarget_start_lights = newer Snowknife behaviour."""
    R=nc_ssf.SSF(retail_xsf); names=map_instances(retail_map)
    E=lambda n:os.path.join(export_dir,n)
    inst=json.load(open(E('Instances.json')))['Instances']
    splines=json.load(open(E('Splines.json')))['Splines'] if os.path.exists(E('Splines.json')) else []
    doc=json.load(open(E('Effects.json'))) if os.path.exists(E('Effects.json')) else {}
    effects,slots,functions,wiring=compile_effects(doc,R.effects,R.slots,R.functions,len(splines))
    # physics provenance (CanonicalMapProps.Source.Load)
    ext=(doc.get('extensions') or {}).get('slopesmith') or {}; phys_src={}
    for pid,v in (ext.get('nativeCollisions') or {}).items():
        lvl=((v or {}).get('physicsSource') or {}).get('level')
        if lvl:
            for g in (ext.get('bakedGroups') or {}).get(pid) or []:
                if g: phys_src[sanitize_group(g)]=lvl
    rows=retail_rows(R,names)
    for k,I in enumerate(inst):
        name=I.get('InstanceName','')
        w=wiring.get(name)
        fx=w['slot'] if w else -1; uv=w['uvs'] if w else bool(I.get('UVScroll'))
        phys=I.get('PhysicsIndex',-1)
        if phys>=0 and name in phys_src and not same_course(phys_src[name]): phys=-1
        rows.append(dict(U0=I.get('U0',0),Bounce=I.get('PlayerBounceAmmount',0),U2=I.get('U2',0),Visable=I.get('Visable',False),
            PlayerCollision=I.get('PlayerCollision',False),PlayerBounce=I.get('PlayerBounce',False),U241=I.get('Unknown241',False),
            UVScroll=uv if w else bool(I.get('UVScroll')),Surface=I.get('SurfaceType',0),Mode=I.get('CollsionMode',0),Fx=fx,U8=I.get('U8',0),
            Physics=phys,Coll=[('E',k,p) for p in I.get('CollsionModelPaths') or [] if p],Name=name))
    # SSFGenerate: collision pointers + object properties, deduplicated in instance order
    coll=[]; ckey=[]; props=[]; pkey=[]; states=[]
    for r in rows:
        ci=-1
        if r['Coll']:
            key=tuple(r['Coll'])
            if key in ckey: ci=ckey.index(key)
            else:
                ckey.append(key)
                coll.append([R.collision[c[1]][c[2]] if c[0]=='R' else load_collision_obj(E(os.path.join('Collision',c[2]))) for c in key])
                ci=len(coll)-1
        fl=_flags(r['Visable'],r['U241'],r['UVScroll'],r['PlayerBounce'],r['PlayerCollision'])
        key=(float(f32(r['U0'])),float(f32(r['Bounce'])),r['U2'],fl,r['Surface'],r['Physics'],r['Fx'],r['U8'],ci)   # SSFGenerate's test never compares the collision mode
        if key in pkey: states.append(pkey.index(key)); continue
        pkey.append(key); props.append([r,fl,ci]); states.append(len(props)-1)
    # DropDanglingSplineNodes
    ns=len(splines)
    def dangling(rec):
        mt=struct.unpack_from('<i',rec)[0]
        if mt==25: si=struct.unpack_from('<i',rec,8)[0]; return si<-1 or si>=ns
        if mt==2 and struct.unpack_from('<i',rec,8)[0]==1: si=struct.unpack_from('<i',rec,12)[0]; return si<-1 or si>=ns
        return False
    effects=[[e for e in lst if not dangling(e)] for lst in effects]
    functions=[(nm,[e for e in lst if not dangling(e)]) for nm,lst in functions]
    # CourseCollision.Repair
    if repair_collision: coll=[repair(m) for m in coll]
    out=[]
    for r,fl,ci in props:
        mode,phys=r['Mode'],r['Physics']
        missing=mode==3 and not (0<=phys<len(R.physics)); lost=mode==1 and 0<=ci<len(coll) and not coll[ci]
        if repair_collision and (missing or lost): mode,phys,ci=2,-1,-1
        idx=phys if mode==3 else ci
        out.append(struct.pack('<ffHHihhhh',float(f32(r['U0'])),float(f32(r['Bounce'])),r['U2']&0xFFFF,fl,r['Surface'],mode,idx,r['Fx'],r['U8']))
    # CourseStartLights.Retarget
    n_ret=len(R.states); retarget=None
    fnames=[nm.split(b'\0')[0].decode('latin1') for nm,_ in functions]
    cd=[lst for nm,lst in zip(fnames,[l for _,l in functions]) if nm.lower()=='countdownstart']
    if cd:
        orig=[]
        for e in cd[0]:
            if struct.unpack_from('<i',e)[0]==7:
                ix=struct.unpack_from('<i',e,8)[0]
                if 0<=ix<n_ret and not rows[ix]['Visable'] and START_LIGHT.match(names[ix]) and ix not in orig: orig.append(ix)
        rep=[]
        for k,I in enumerate(inst):
            if I.get('Visable') and I.get('LTGState')!=2 and START_LIGHT.match(I.get('InstanceName','')):
                m=models[I['ModelID']]
                if any(0<=md['MaterialID']<len(materials) and len(materials[md['MaterialID']].get('TextureFlipbook') or [])>=5
                       for o in m['ModelObjects'] for md in o.get('MeshData') or []): rep.append(n_ret+k)
        if len(orig[:2])==1 and len(rep[:2])==1:
            retarget=(orig[0],rep[0])
        if retarget and retarget_start_lights:
            new=[]
            for nm,(raw,lst) in zip(fnames,functions):
                if nm.lower() in ('countdownstart','hidestartgate'):
                    lst=[e[:8]+struct.pack('<i',rep[0])+e[12:] if struct.unpack_from('<i',e)[0]==7 and struct.unpack_from('<i',e,8)[0]==orig[0] else e for e in lst]
                new.append((raw,lst))
            functions=new
    S=nc_ssf.SSF(); S.u1,S.u2,S.u3=1966592,1053952,0.006
    S.slots=slots; S.physics=R.physics; S.collision=coll; S.effects=effects; S.functions=functions
    S.props=out; S.states=states
    S.splines=[struct.pack('<hhI',(s.get('U0') or 1),(s.get('U1') or 1),s.get('SplineStyle',0)&0xFFFFFFFF) for s in splines]
    return S.write(),dict(effect_slots=len(slots),effects=len(effects),collision=len(coll),object_properties=len(out),start_lights=retarget)
