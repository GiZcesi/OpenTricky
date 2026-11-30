"""Texture slot assignment for a custom course built on the retail Garibaldi Xbox file.
Same rule as Snowknife's PS2 build (RepackService: ReferencedOriginalTextureSlots + reuse-then-append):
  * slot 0 and every texture a retail material or retail flipbook uses stay as they are (protected);
  * every texture the export uses, in first-seen order (terrain patches, then each material's texture
    followed by its flipbook frames), goes into the next free slot; when the free retail slots run out the
    bank grows past the retail count;
  * meshes with no material get one flat grey page (16x16, 153,153,153), installed last."""
import struct, re
UNTEXTURED='<untextured>'
BARE=re.compile(r'^(\d{4})\.png$',re.I)

def protected_slots(xbd):
    s={0}
    for m in xbd.materials():
        t=struct.unpack_from('<h',m,0)[0]
        if t>=0: s.add(t)
    for f in xbd.flipbooks(): s.update(f)
    return s

def foreign_order(patches,materials,any_untextured):
    seen=set(); order=[]
    def add(name):
        if name and not BARE.match(name) and name not in seen: seen.add(name); order.append(name)
    for p in patches: add(p.get('TexturePath'))
    for m in materials:
        add(m.get('TexturePath'))
        for f in m.get('TextureFlipbook') or []: add(f)
    if any_untextured: order.append(UNTEXTURED)
    return order

def assign(xbd,patches,materials,any_untextured):
    """-> (slot_of: name -> slot, n_textures). Bare 'NNNN.png' names keep their retail slot."""
    n=xbd.n['tex']; prot=protected_slots(xbd)
    free=[i for i in range(n) if i not in prot]
    order=foreign_order(patches,materials,any_untextured); slot={}
    for k,name in enumerate(order):
        slot[name]=free[k] if k<len(free) else n+(k-len(free))
    total=max(n,n+len(order)-len(free))
    def lookup(name):
        if not name: return -1
        m=BARE.match(name)
        return int(m.group(1)) if m else slot[name]
    return lookup,slot,total
