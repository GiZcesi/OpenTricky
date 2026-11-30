"""Encode SSF effect nodes (SSX-Library's SSF JSON dialect: {MainType, typeN...}) into the binary records of
SSFHandler.SaveEffectData. Only the node kinds Slopesmith exports are covered; anything else is refused."""
import struct
F,I='f','i'
U=lambda n,t: [(f'U{k}',t) for k in range(n)]
T0={0:('type0Sub0',[(f'U{k}',F) for k in range(6)]),
    2:(None,[('Debounce',F)]), 5:(None,[('DeadNodeMode',I)]),
    6:('Counter',[('Count',I),('U1',F)]),
    7:('Boost',[('Mode',I),('U1',F),('U2',F),('BoostAmount',F),('BoostDir','v3')]),
    10:('UVScroll',[('U0',I)]+[(f'U{k}',F) for k in range(1,6)]),
    11:('TextureFlip',[('U0',I),('Direction',I),('Speed',F),('Length',F),('U4',I)]),
    12:('Fence',[('U0',I),('FlexAmmount',F)]),
    13:('type0Sub13',[('U0',I),('U1',F),('U2',F),('U3',I)]),
    14:('type0Sub14',[('U0',F),('U1',F)]),
    15:('type0Sub15',[('U0',F),('U1',F),('U2',I),('U3',I),('U4',F)]),
    17:('CrowdEffect',[('U0',I),('U1',I),('U2',I)]),
    18:('type0Sub18',[('U0',F),('U1',F),('U2',I),('U3',I),('U4',F),('U5',F),('U6',F)]),
    20:('type0Sub20',[('U0',I),('U1',F),('U2',F),('U3',I),('U4',I),('U5',I)]+[(f'U{k}',F) for k in range(6,10)]),
    23:(None,[]),
    24:('type0Sub24',[('U0',I),('U1',I),('U2',F),('U3',F),('U4',I),('U5',I),('U6',I)]+[(f'U{k}',F) for k in range(7,19)]),
    256:('type0Sub256',[('U0',I)]+[(f'U{k}',F) for k in range(1,6)]+[('U6',I),('U7',I)]),
    257:('type0Sub257',[('U0',I),('U1',I),('U2',F),('U3',F),('U4',I),('U5',F),('U6',I),('U7',I)]),
    258:('type0Sub258',[('U0',I),('U1',I),('U2',F),('U3',F),('U4',I),('U5',F),('U6',I),('U7',I),('U8',F),('U9',F),('U10',F),('U11',I)])}
T2={0:('type2Sub0',[('U0',I),('U1',I)]+[(f'U{k}',F) for k in range(2,49)]+[('U49',I),('U50',I)]),
    1:('SplineAnimation',[('SplineIndex',I),('U1',I),('U2',I),('InstanceCount',I),('AnimationSpeed',F),('U5',F),('U6',I),('U7',F),('R',F),('G',F),('B',F)]),
    2:('type2Sub2',[(f'U{k}',I) for k in range(51)])}
OTHER={3:('type3',[('U0',I),('U1',F)]),4:(None,[('WaitTime',F)]),5:('type5',[('U0',I),('U1',F),('U2',I)]),
       7:('Instance',[('InstanceIndex',I),('EffectIndex',I)]),8:(None,[('SoundPlay',I)]),9:('type9',[('U0',I),('U1',F)]),
       13:(None,[('type13',F)]),14:(None,[('MultiplierScore',F)]),17:(None,[('type17',F)]),18:(None,[('type18',F)]),
       21:(None,[('FunctionRunIndex',I)]),24:(None,[('TeleportInstanceIndex',I)]),25:('Spline',[('SplineIndex',I),('Effect',I)])}

def _pack(obj,spec):
    b=b''
    for name,t in spec:
        v=obj.get(name,0) if obj else 0
        if v is None: v=0
        if t=='v3': b+=struct.pack('<3f',*(v if isinstance(v,list) else [v.get('X',0),v.get('Y',0),v.get('Z',0)]))
        elif t==F: b+=struct.pack('<f',float(v))
        else: b+=struct.pack('<i',int(v))
    return b

def encode(node):
    mt=node['MainType']
    if mt==0:
        t=node['type0']; sub=t['SubType']
        if sub not in T0: raise ValueError(f'effect node 0/{sub} not supported')
        key,spec=T0[sub]; body=struct.pack('<i',sub)+_pack(t[key] if key else t,spec)
    elif mt==2:
        t=node['type2']; sub=t['SubType']
        if sub not in T2: raise ValueError(f'effect node 2/{sub} not supported')
        key,spec=T2[sub]; body=struct.pack('<i',sub)+_pack(t[key],spec)
    elif mt in OTHER:
        key,spec=OTHER[mt]; body=_pack(node[key] if key else node,spec)
    else: raise ValueError(f'effect node type {mt} not supported')
    return struct.pack('<iI',mt,8+len(body))+body
