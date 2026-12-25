"""Carry the surface and distal joints together when moving limb pivots."""
from mathutils import Vector
from collections import defaultdict


def wrist_transition(obj,mapping,src,scale,shift):
    """Spread forearm to palm flexion over a wrist-width band in rest space."""
    groups=obj.vertex_groups
    edits=0
    for side in ('Left','Right'):
        wrist=src[side+'Hand']
        axis=wrist-src[side+'ForeArm']
        band=axis.length*.145
        axis.normalize()
        hand=next((g.index for g in groups if mapping.get(g.name)==side+'Hand'),None)
        if hand is None:continue
        fore={g.index for g in groups if mapping.get(g.name)==side+'ForeArm' or
              g.name in (side+'ForeArm_rot','ArmRoll_'+side[0],'UDE_MD_'+side[0]+'__rot_TE_'+side[0]+'__x50')}
        for v in obj.data.vertices:
            weights={g.group:g.weight for g in v.groups if g.weight>.00001}
            f=sum(weights.get(i,0) for i in fore)
            h=weights.get(hand,0)
            if f<=0 or h+f<.9 or (not h and len(weights)>=4):continue
            delta=scale*(obj.matrix_world@v.co)+shift-wrist
            x=delta.dot(axis)/band
            if abs(x)>=1 or delta.length>band*2:continue
            t=.5+.5*x
            goal=t*t*(3-2*t)
            change=((h+f)*goal-h)*.65*(1-x*x)
            for i in fore & weights.keys():
                groups[i].add([v.index],weights[i]*(1-change/f),'REPLACE')
            groups[hand].add([v.index],h+change,'REPLACE')
            edits+=1
    return edits


def web_transition(obj,mapping,shared):
    """Distribute exceptional short web edges over the connected knuckle rows."""
    import re,heapq
    names=[g.name for g in obj.vertex_groups]
    palm={i for i,n in enumerate(names) if mapping.get(n,'').endswith('Hand')}
    if not palm:return 0
    base={i for i,n in enumerate(names) if re.fullmatch(
        r'(?:Left|Right)Hand(?:Index|Middle|Ring|Pinky)1|(?:HITO|NAKA|KUSU|KO)3_[LR]|(?:I?index|Index|Middle|Ring|Pinky)_01_[LR]',n)}
    pos=[obj.matrix_world@v.co for v in obj.data.vertices]
    weights=[{g.group:g.weight for g in v.groups if g.weight>.00001} for v in obj.data.vertices]
    key=[tuple(round(c*10000) for c in p) for p in pos]
    rings=defaultdict(list)
    for i,k in enumerate(key):rings[k].append(i)
    links=defaultdict(dict)
    seeds=defaultdict(set)
    for edge in obj.data.edges:
        i,j=edge.vertices
        a,b=weights[i],weights[j]
        if not a or not b:continue
        x,y=max(a,key=a.get),max(b,key=b.get)
        if x not in base or y not in base:continue
        dist=(pos[i]-pos[j]).length
        if dist>.016:continue
        links[key[i]][key[j]]=links[key[j]][key[i]]=dist
        if x!=y and dist<.004 and min(a[x],b[y])>.55:
            seeds[tuple(sorted((x,y)))].update((key[i],key[j]))
    nearest={}
    for pair,roots in seeds.items():
        queue=[(0.,k) for k in roots]
        heapq.heapify(queue)
        visited=set()
        while queue:
            distance,k=heapq.heappop(queue)
            if k in visited or distance>=.012:continue
            visited.add(k)
            if (distance,pair)<nearest.get(k,(1.,())):nearest[k]=(distance,pair)
            for dest,length in links[k].items():heapq.heappush(queue,(distance+length,dest))
    count=0
    for k,(distance,(x,y)) in nearest.items():
        ring=rings[k]
        if any(max(weights[i],key=weights[i].get,default=None) not in (x,y) for i in ring):continue
        if any(len(weights[i].keys()|{x,y})>4 for i in ring):continue
        t=distance/.012
        mix=.88*(1-t*t*(3-2*t))
        for i in ring:
            a,b=weights[i].get(x,0),weights[i].get(y,0)
            shift=(b-a)*.5*mix
            obj.vertex_groups[x].add([i],a+shift,'REPLACE')
            obj.vertex_groups[y].add([i],b-shift,'REPLACE')
            shared[k]=(obj,{names[g]:w for g,w in weights[i].items()}|
                       {names[x]:a+shift,names[y]:b-shift})
            count+=1
    return count


def palm_transition(obj,mapping):
    """Blend only neighbouring palm and proximal-phalanx weights on the same digit."""
    names=[g.name for g in obj.vertex_groups]
    palms={i for i,n in enumerate(names) if mapping.get(n,'').endswith('Hand')}
    if not palms:return 0
    import re
    base={i for i,n in enumerate(names) if re.fullmatch(
        r'(?:Left|Right)Hand(?:Thumb|Index|Middle|Ring|Pinky)1|(?:OYA|HITO|NAKA|KUSU|KO)1_[LR]|(?:Thumb|I?index|Index|Middle|Ring|Pinky)_01_[LR]',n)}
    if not base:return 0
    weights=[{g.group:g.weight for g in v.groups if g.weight>.00001} for v in obj.data.vertices]
    adjacent=defaultdict(set)
    for edge in obj.data.edges:
        i,j=edge.vertices
        a,b=weights[i],weights[j]
        ids=a.keys()|b.keys()
        if len(ids&palms)!=1 or len(ids&base)!=1:continue
        if min(sum(w.get(g,0) for g in ids&(palms|base)) for w in (a,b))<.6:continue
        if (obj.matrix_world.to_3x3()@(obj.data.vertices[i].co-obj.data.vertices[j].co)).length>.025:continue
        adjacent[i].add(j)
        adjacent[j].add(i)
    # UV and normal splits have different edge rings but one skin position.
    rings=defaultdict(list)
    for v in obj.data.vertices:
        rings[tuple(round(c*10000) for c in obj.matrix_world@v.co)].append(v.index)
    edits=0
    for ring in rings.values():
        i=ring[0]
        neighbors=set().union(*(adjacent.get(j,()) for j in ring))-set(ring)
        if not neighbors or any(weights[j]!=weights[i] for j in ring):continue
        ids=set(weights[i]).union(*(weights[j] for j in neighbors))
        if len(ids&base)!=1:continue
        palm,=ids&palms
        digit,=ids&base
        def mass(j):return weights[j].get(palm,0)+weights[j].get(digit,0)
        if len(weights[i])>=4 and not {palm,digit}<=weights[i].keys():continue
        old=weights[i].get(palm,0)/mass(i)
        avg=sum(weights[j].get(palm,0)/mass(j) for j in neighbors)/len(neighbors)
        if abs(old-avg)<.10:continue
        value=old+.25*(avg-old)
        for group,w in ((palm,value),(digit,1-value)):
            obj.vertex_groups[group].add(ring,w*mass(i),'REPLACE')
        edits+=len(ring)
    return edits


def shoulder_transition(obj):
    # Rebalance the arm/clavicle boundary after the auxiliary bones were
    # remapped. Never propagate bust, cloth or face weights across the seam.
    arm=('arm_', 'kata_', 'leftarm', 'rightarm', 'shoulderroll')
    body=('chest','spine','mune','sakotsu','shoulder_', 'leftclavicle','rightclavicle',
          'leftshoulder','rightshoulder')
    names=[g.name.lower() for g in obj.vertex_groups]
    if not any(n.startswith(arm) for n in names):return 0
    weights=[{g.group:g.weight for g in v.groups if g.weight>0} for v in obj.data.vertices]
    def amount(w,labels):
        return sum(v for g,v in w.items() if names[g].startswith(labels))
    mass=[amount(w,arm) for w in weights]
    trunk=[amount(w,body) for w in weights]
    neighbors=defaultdict(list)
    for e in obj.data.edges:
        i,j=e.vertices
        if min(mass[i]+trunk[i],mass[j]+trunk[j])<.74:continue
        if abs(mass[i]-mass[j])<.25:continue
        neighbors[i].append(j)
        neighbors[j].append(i)
    for i,adj in neighbors.items():
        current=weights[i]
        mixed=defaultdict(float)
        for g,w in current.items():
            mixed[g]=w*(.74 if names[g].startswith(arm+body) else 1)
        for j in adj:
            for g,w in weights[j].items():
                if names[g].startswith(arm+body):
                    mixed[g]+=.26*w*(mass[i]+trunk[i])/(len(adj)*(mass[j]+trunk[j]))
        for g in current:obj.vertex_groups[g].remove([i])
        keep=sorted(mixed.items(),key=lambda item:-item[1])[:4]
        total=sum(w for g,w in keep)
        for g,w in keep:obj.vertex_groups[g].add([i],w/total,'REPLACE')
    return len(neighbors)


def redistribute(obj, mapping):
    groups=obj.vertex_groups
    edits=[]
    for vertex in obj.data.vertices:
        current={groups[g.group].name:g.weight for g in vertex.groups if g.weight>0}
        if not current.keys() & mapping.keys():
            continue
        result={}
        for key,w in current.items():
            for name,portion in mapping.get(key,((key,1.),)):
                result[name]=result.get(name,0)+w*portion
        if len(result)>4:
            result=dict(sorted(result.items(),key=lambda item:-item[1])[:4])
            total=sum(result.values())
            result={name:w/total for name,w in result.items()}
        edits.append((vertex.index,current,result))
    for i,old,new in edits:
        for key in old.keys()-new.keys():
            groups[key].remove([i])
        for key,w in new.items():
            if old.get(key)!=w:
                (groups.get(key) or groups.new(name=key)).add([i],w,'REPLACE')
    return len(edits)


def shoulder_islands(objects, pivots):
    """Track coincident source corners on one skeleton, including multi-way UV splits."""
    groups=defaultdict(list)
    for obj in objects:
        if obj.type!='MESH':continue
        rig=obj.find_armature()
        if not rig:continue
        for v in obj.data.vertices:
            if not v.groups:continue
            p=obj.matrix_world@v.co
            if any((p-q).length_squared < .16**2 for q in pivots):
                groups[rig,tuple(round(c,5) for c in p)].append((obj,v.index))
    return [g for g in groups.values() if len(g)>1]

def bind_shoulders(groups):
    # Keep UVs, corner normals, material boundaries and authored shape deltas.
    result=[]
    for group in groups:
        rows=sorted(group,key=lambda x:(x[0].name,x[1]))
        weights=defaultdict(float)
        for obj,i in rows:
            for g in obj.data.vertices[i].groups:
                weights[obj.vertex_groups[g.group].name]+=g.weight
        if not any(w>0 and n.lower().startswith(('arm_', 'kata_', 'leftarm','rightarm',
            'shoulderroll','leftshoulder','rightshoulder','waki_')) for n,w in weights.items()):continue
        keep=sorted(((w,n) for n,w in weights.items() if w>0),reverse=True)[:4]
        total=sum(w for w,n in keep)
        if not all(n in rows[0][0].find_armature().data.bones for w,n in keep):continue
        for obj,i in rows:
            for idx in [g.group for g in obj.data.vertices[i].groups]:
                obj.vertex_groups[idx].remove([i])
            for w,n in keep:
                group=obj.vertex_groups.get(n) or obj.vertex_groups.new(name=n)
                group.add([i],w/total,'REPLACE')
        result.append([[obj.name,i] for obj,i in rows])
    return result


def adapt(objects,profile,mapping,scale,shift,pos):
    bones={b.name:o.matrix_world@b.head_local for o in objects if o.type=='ARMATURE'
           for b in o.data.bones if b.name in mapping}
    src={mapping[n]:v*scale+shift for n,v in bones.items()}
    offsets={k:pos(k)-p for k,p in src.items()}
    report={'beforeMm':{k:round(d.length*1000,3) for k,d in offsets.items()},'weights':{},'vertices':{}}
    # The imported shoe already includes its sole/heel height. Interpolate the
    # knee adjustment down to zero vertical travel at the ankle, retaining the
    # shoe silhouette while still correcting lateral and depth misalignment.
    for side in ('Left','Right'):
        offsets[side+'Foot'].z=0
    # These MLTD drivers have no native name. Nearest-pivot fallback can
    # assign neck vertices to the arm and mid humerus vertices to the elbow.
    helpers={'KUBI_RT__twist_x0':(('KUBI',1.),)}
    for suffix in ('L','R'):
        helpers['KATA_MD_'+suffix+'__twist_x50']=(('KATA_'+suffix,1.),)
        # The armpit helper interpolates towards KATA, not a rigid arm.
        helpers[f'WAKI_{suffix}__slerp_KATA_{suffix}__i30_x0']=(
            ('SAKOTSU_'+suffix,.7),('KATA_'+suffix,.3))
        helpers[f'SAKOTSU_RT_{suffix}__const_KATA_{suffix}__rot_SAKOTSU_{suffix}__x0']=(
            ('SAKOTSU_'+suffix,1.),)
    zero=Vector((0,0,0))
    def smooth(t):
        t=min(1,max(0,t))
        return t*t*(3-2*t)
    def along(p,side,chain,axis):
        a,b,c=[side+k for k in chain]
        if (src[b][axis]-src[a][axis])*(p[axis]-src[b][axis])>0:
            a,b=b,c
        span=src[b][axis]-src[a][axis]
        if abs(span)<.025:
            raise ValueError('Invalid limb span '+a)
        t=min(1,max(0,(p[axis]-src[a][axis])/span))
        return offsets[a].lerp(offsets[b],t)
    left=1 if src['LeftHand'].x>0 else -1
    def displacement(p):
        side='Left' if p.x*left>0 else 'Right'
        if p.z<src['Hips'].z:
            d=along(p,side,('UpLeg','Leg','Foot'),2)
            return d*smooth((src['Hips'].z-p.z)/max(.04,src['Hips'].z-src[side+'UpLeg'].z))*smooth(abs(p.x)/.045)
        return along(p,side,('Arm','ForeArm','Hand'),0)
    shared={}
    for obj in objects:
        if obj.type=='MESH':
            # UMA already has a roll transition. A second falloff stretched
            # its cuff in the native pointing pose; retain authored wrists.
            if profile!='UMA':
                report.setdefault('wrists',{})[obj.name]=wrist_transition(obj,mapping,src,scale,shift)
            report.setdefault('webs',{})[obj.name]=web_transition(obj,mapping,shared)
    seams=shoulder_islands(objects,[bones[n] for n,k in mapping.items() if k in ('LeftArm','RightArm')])
    for obj in objects:
        if obj.type!='MESH':
            continue
        if profile=='MLTD':
            n=redistribute(obj,helpers)
            if n:report['weights'][obj.name]=n
        report.setdefault('shoulders',{})[obj.name]=shoulder_transition(obj)
    report['sourceShoulders']=bind_shoulders(seams)
    protected=defaultdict(set)
    for group in report['sourceShoulders']:
        for name,index in group:protected[name].add(index)
    for obj in objects:
        if obj.type!='MESH':continue
        mesh=obj.data
        # Blender stores split normals relative to the current face. Preserve
        # authored corner directions across the bind-space displacement,
        # including deliberately sharp folds and distinct material normals.
        saved={loop.index:mesh.corner_normals[loop.index].vector.copy()
               for loop in mesh.loops if loop.vertex_index in protected[obj.name]}
        if shared:
            # One glove may be split into a fabric mesh and a skin mesh.
            # Apply the same bind weights at their common boundary.
            for vertex in obj.data.vertices:
                key=tuple(round(c*10000) for c in obj.matrix_world@vertex.co)
                if key not in shared or shared[key][0]==obj:continue
                ws=shared[key][1]
                if not all(n in obj.vertex_groups for n in ws):continue
                for idx in [g.group for g in vertex.groups]:
                    obj.vertex_groups[idx].remove([vertex.index])
                for n,w in ws.items():
                    obj.vertex_groups[n].add([vertex.index],w,'REPLACE')
        if profile=='UMA':
            report.setdefault('palms',{})[obj.name]=palm_transition(obj,mapping)
        mat=obj.matrix_world
        inv=mat.to_3x3().inverted()
        names=[g.name.lower() for g in obj.vertex_groups]
        keys=obj.data.shape_keys
        count=0
        for v in obj.data.vertices:
            p=scale*(mat@v.co)+shift
            if p.z>=src['Hips'].z:
                # Include sleeves and gloves but never displace hair, head or torso.
                weight=sum(g.weight for g in v.groups if names[g.group].startswith((
                    'leftarm','rightarm','leftforearm','rightforearm','lefthand','righthand',
                    'leftelbow','rightelbow','leftshoulder','rightshoulder','arm_','armroll_',
                    'shoulderroll_','elbow_','wrist_','thumb_','index_','iindex_','middle_',
                    'ring_','pinky_','kata_','ude_','hiji_','te_','tekubi_','oya','hito','naka','kusu','ko1','ko2','ko3')))
                if weight<.0001:continue
            else:
                weight=sum(g.weight for g in v.groups if names[g.group].startswith((
                    'leftupleg','rightupleg','leftleg','rightleg','leftfoot','rightfoot',
                    'lefttoe','righttoe','thigh_','knee_','ankle_','toe_','momo_','hiza','ashi','tsuma')))
                if weight<.0001:continue
            d=inv@displacement(p)*min(1,weight)/scale
            if d.length<1e-7:continue
            count+=1
            v.co+=d
            if keys:
                for block in keys.key_blocks:block.data[v.index].co+=d
        if count:report['vertices'][obj.name]=count
        if saved and count:
            mesh.update()
            normals=[n.vector.copy() for n in mesh.corner_normals]
            for i,n in saved.items():normals[i]=n
            mesh.normals_split_custom_set(normals)
    # A finger's residual adjustment is handled at runtime. Its pivot must
    # receive exactly the same wrist displacement as its surrounding skin.
    def distal(b,point):
        parent=b.parent
        while parent:
            key=mapping.get(parent.name,'')
            if key.endswith(('Hand','Foot')):return offsets[key]
            # Use the same bind-space interpolation as the sleeve, including
            # twist bones, elbow helpers and the colliders attached to them.
            if key.endswith(('Arm','ForeArm')):
                side='Left' if key.startswith('Left') else 'Right'
                delta=along(point,side,('Arm','ForeArm','Hand'),0)
                report.setdefault('auxiliaryMm',{})[b.name]=round(delta.length*1000,4)
                return delta
            parent=parent.parent
        return zero
    return report,distal
