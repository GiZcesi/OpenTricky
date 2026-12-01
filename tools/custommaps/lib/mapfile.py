def map_models(path):
    t=open(path,'rb').read().decode('latin1').splitlines(); out=[]; on=False
    for l in t:
        if 'MODELS BEGIN' in l and 'PARTICLE' not in l: on=True; continue
        if 'MODELS END' in l and 'PARTICLE' not in l: break
        if on and l.strip() and not l.startswith('#'):
            s=l.split(); out.append((s[0],int(s[1]),int(s[2])))
    return out

def map_instances(data):
    """Instance names of a course .map (bytes), in index order."""
    t=data.decode('latin1').splitlines(); out=[]; on=False
    for l in t:
        if 'INTERNAL INSTANCES BEGIN' in l: on=True; continue
        if 'INTERNAL INSTANCES END' in l: break
        if on and l.strip() and not l.startswith('#'):
            s=l.split(); out.append((s[0],int(s[1])))
    return [n for n,_ in sorted(out,key=lambda t:t[1])]
